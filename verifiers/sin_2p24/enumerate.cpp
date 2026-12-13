#include "strict.hpp"
#include <omp.h>
using Clock=chrono::steady_clock;
constexpr unsigned NC=1u<<18, W=128;
static_assert(NC%W==0);
struct alignas(64) Slice {Word v[W]{};};
struct Step {
    Word truth;
    int from[6],to;
    bool simple;
    bool invert[4]{};
};
inline Word sel(Word s,Word zero,Word one){ return (s&one)|(~s&zero); }

// A LUT is split by its first two pins. A cofactor which is a constant
// or one signed pin can be evaluated directly. No dependence on x is assumed.
Step prepare(const Node &h){
    Step s{};
    s.truth=h.truth;
    s.from[0]=1; s.from[1]=2;
    s.simple=true;
    for(int z=0;z<4;z++){
        Word mask=0x1111111111111111ULL<<z;
        bool found=false;
        for(int k=1;k<h.n;k++) {
            Word candidate=k==1 ? 0 : stripe[k];
            Word diff=(candidate^h.truth)&mask;
            if(diff==0 || diff==mask){
                s.from[2+z]=k==1 ? 0 : k+1;
                s.invert[z]=(diff!=0);
                found=true; break;
            }
        }
        if(!found){s.simple=false;break;}
    }
    if(!s.simple) for(int j=0;j<6;++j) s.from[j]=j<h.n?j+1:0;
    return s;
}
inline void eval(const Step &s,const Slice *pool,Slice &out) {
    auto a=pool[s.from[0]].v,b=pool[s.from[1]].v,c=pool[s.from[2]].v,
         d=pool[s.from[3]].v,e=pool[s.from[4]].v,f=pool[s.from[5]].v;
    Word *dest=out.v;
    if(s.simple) {
        Word z0=-Word(s.invert[0]),z1=-Word(s.invert[1]),z2=-Word(s.invert[2]),z3=-Word(s.invert[3]);
        #pragma omp simd
        for(unsigned k=0;k<W;k++){
            dest[k]=sel(b[k],sel(a[k],c[k]^z0,d[k]^z1),sel(a[k],e[k]^z2,f[k]^z3));
        }
        return;
    }
    // The 16 possible functions of pins 0 and 1. The other four pins
    // select one nibble in the truth table via a binary mux tree.
    alignas(64) Word t[16][W];
    #pragma omp simd
    for(unsigned k=0;k<W;k++){
        Word x=a[k],y=b[k];
        t[0][k]=0;        t[1][k]=~x&~y; t[2][k]=x&~y;  t[3][k]=~y;
        t[4][k]=~x&y;     t[5][k]=~x;    t[6][k]=x^y;   t[7][k]=~(x&y);
        t[8][k]=x&y;      t[9][k]=~(x^y);t[10][k]=x;    t[11][k]=x|~y;
        t[12][k]=y;       t[13][k]=~x|y; t[14][k]=x|y;  t[15][k]=~Word(0);
    }
    const Word *p[16];
    for(unsigned j=0;j<16;j++) p[j]=t[(s.truth>>(4*j))&15];
    #pragma omp simd
    for(unsigned k=0;k<W;k++){
        Word v0=sel(d[k],sel(c[k],p[0][k],p[1][k]),sel(c[k],p[2][k],p[3][k]));
        Word v1=sel(d[k],sel(c[k],p[4][k],p[5][k]),sel(c[k],p[6][k],p[7][k]));
        Word v2=sel(d[k],sel(c[k],p[8][k],p[9][k]),sel(c[k],p[10][k],p[11][k]));
        Word v3=sel(d[k],sel(c[k],p[12][k],p[13][k]),sel(c[k],p[14][k],p[15][k]));
        dest[k]=sel(f[k],sel(e[k],v0,v1),sel(e[k],v2,v3));
    }
}
struct Schedule {
    int slots=1;
    array<int,24> inputs;
    array<int,25> outputs;
    vector<Step> steps;
    Schedule(const Net &net) {
        vector<int> uses(net.g.size()),slot(net.g.size()),recycled;
        for(int id:net.order){
            auto &h=net.g[id];
            for(int i=0;i<h.n;i++) ++uses[h.fan[i]];
        }
        for(int out:net.po) ++uses[out];
        for(int i=0;i<24;i++) inputs[i]=slot[net.pi[i]]=slots++;
        Slice local[7]{},test{};
        for(int i=0;i<6;i++) fill_n(local[i+1].v,W,stripe[i]);
        int simple=0;
        for(int id:net.order){
            const Node &h=net.g[id];
            Step s=prepare(h); simple+=s.simple;
            // Test the actual evaluation kernel on every input of this LUT.
            eval(s,local,test);
            for(Word w:test.v) assert(w==h.truth);
            for(int &arg:s.from) if(arg) {
                assert(arg<=h.n); arg=slot[h.fan[arg-1]]; assert(arg>0);
            }
            if(recycled.empty()) s.to=slots++;
            else {s.to=recycled.back();recycled.pop_back();}
            slot[id]=s.to;
            for(int arg:s.from) assert(arg!=s.to);
            steps.push_back(s);
            for(int i=0;i<h.n;i++) {
                int v=h.fan[i]; assert(uses[v]>0);
                if(!--uses[v]) {recycled.push_back(slot[v]); slot[v]=0;}
            }
            if(!uses[id]) {recycled.push_back(slot[id]);slot[id]=0;}
        }
        for(int i=0;i<25;i++) {outputs[i]=slot[net.po[i]]; assert(outputs[i]);}
        cout<<"steps="<<steps.size()<<" direct_cofactors="<<simple<<" slots="<<slots
            <<" slice_width="<<W<<" local_truth_checks=PASS"<<endl;
    }
};
int main(int argc,char **argv) try {
    if(argc<2||argc>3) return 3;
    auto zero=Clock::now();
    auto seconds=[&](){return chrono::duration<double>(Clock::now()-zero).count();};
    Net base; base.parse("sin.blif",true);
    Net candidate; candidate.parse(argv[1],string(argv[1])=="sin.blif");
    assert(candidate.input==base.input && candidate.output==base.output);
    Schedule tab(candidate); candidate=Net{};
    vector<Word> ref(NC*25);
    ifstream file(argc==3?argv[2]:"aiger.tt",ios::binary);
    if(!file.read((char*)ref.data(),ref.size()*8) || file.peek()!=EOF) throw runtime_error("bad reference length");
    vector<unsigned char> visits(NC,0);
    uint64_t total_inputs_checked=0,checked_words=0,different=0;
    unsigned first=UINT32_MAX;
    cout<<"setup_seconds="<<seconds()<<" threads="<<omp_get_max_threads()<<endl;
    assert(omp_get_max_threads()>=1);
    #pragma omp parallel reduction(+:total_inputs_checked,checked_words,different) reduction(min:first)
    {
        vector<Slice> pool(tab.slots); // slot zero always contains the zero word
        #pragma omp for schedule(static,1)
        for(unsigned start=0;start<NC;start+=W) {
            for(unsigned i=0;i<24;i++){
                Word *v=pool[tab.inputs[i]].v;
                for(unsigned k=0;k<W;k++){
                    unsigned x=(start+k)*64;
                    v[k]=i<6 ? stripe[i] : Word(0)-Word((x>>i)&1);
                }
            }
            for(const Step &s:tab.steps) eval(s,pool.data(),pool[s.to]);
            for(unsigned k=0;k<W;k++) {
                unsigned chunk=start+k;
                for(unsigned j=0;j<25;j++){
                    Word got=pool[tab.outputs[j]].v[k], target=ref[j*NC+chunk];
                    Word diff=got^target;
                    if(diff){
                        unsigned x=chunk*64+countr_zero(diff);
                        unsigned key=x*25+j;
                        if(key<first) {
                            first=key;
                            #pragma omp critical
                            cerr<<"Mismatch x="<<x<<" sin["<<j<<"] target="<<((target>>(x%64))&1)
                                <<" actual="<<((got>>(x%64))&1)<<" t="<<seconds()<<endl;
                        }
                        different+=popcount(diff);
                    }
                    ++checked_words;
                }
                ++visits[chunk]; total_inputs_checked+=64;
            }
            if(start%(NC/16)==0) {
                #pragma omp critical
                cout<<"slice_start="<<start<<" t="<<seconds()<<endl;
            }
        }
    }
    for(auto v:visits) assert(v==1);
    assert(total_inputs_checked == 16777216);
    assert(checked_words == 25ull*262144);
    cout<<"chunks="<<visits.size()<<" visits=1_each inputs="<<total_inputs_checked
        <<" bits="<<checked_words*64<<" mismatches="<<different;
    if(different) cout<<" first_x="<<first/25<<" first_po="<<first%25;
    cout<<" seconds="<<seconds()<<endl;
    return different?2:0;
} catch(const exception &e) {
    cerr<<"REJECTED "<<e.what()<<endl;
    return 3;
}

