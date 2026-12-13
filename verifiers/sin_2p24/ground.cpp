#include <array>
#include <cassert>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
using namespace std;
using Word=uint64_t;
constexpr unsigned NC=1u<<18;
void require(bool b) { if(!b) throw runtime_error("bad AIGER or I/O"); }
unsigned delta(istream &s) {
    uint64_t acc=0;
    for (int k=0;k<35;k+=7) {
        int c=s.get(); require(c>=0);
        acc|=uint64_t(c&127)<<k;
        if (c<128) { require(acc<=UINT32_MAX); return acc; }
    }
    throw runtime_error("oversized delta");
}
int main() {
    ifstream f("sin.aig",ios::binary);
    string line;
    require(bool(getline(f,line)));
    cout<<line<<'\n';
    istringstream header(line);
    string tag,junk; unsigned m,pi,lat,po,ng;
    require(bool(header>>tag>>m>>pi>>lat>>po>>ng) && !(header>>junk));
    require(tag=="aig" && pi==24 && po==25 && lat==0 && m==pi+ng && m<100000);
    array<unsigned,25> outs;
    for(auto &v:outs) {
        require(bool(getline(f,line)));
        istringstream t(line); require(bool(t>>v) && !(t>>junk) && v<=2*m+1);
    }
    vector<array<unsigned,2>> gates(m+1);
    for (unsigned id=pi+1;id<=m;id++) {
        unsigned d=delta(f); require(d && d<=2*id);
        unsigned a=2*id-d,e=delta(f); require(e<=a);
        gates[id]={a,a-e};
    }
    array<string,49> names;
    while(getline(f,line) && line!="c"){
        require(!line.empty() && (line[0]=='i'||line[0]=='o'));
        istringstream t(line.substr(1)); unsigned i; string name;
        require(bool(t>>i>>name) && !(t>>junk));
        bool input=line[0]=='i';
        require(i<(input?24u:25u));
        require(name==(input?"a[":"sin[")+to_string(i)+"]");
        auto &slot=names[i+(input?0:24)];
        require(slot.empty()); slot=name;
    }
    ofstream ports("aig.ports");
    for(auto &n:names) { require(!n.empty()); ports<<n<<"\n"; }
    ports.close(); require(ports.good());
    // Bit b of word c is the input assignment x=64*c+b. Each literal
    // has its own slot, including constants, so negation is explicit.
    vector<Word> literal(2*(m+1)),table(25*NC);
    literal[0]=0; literal[1]=~Word(0);
    for(unsigned i=0;i<6;++i){
        Word stripe=0;
        for(unsigned b=0;b<64;b++) stripe|=Word((b>>i)&1)<<b;
        literal[2*i+2]=stripe; literal[2*i+3]=~stripe;
    }
    unsigned total_inputs_checked=0;
    for(unsigned c=0;c<NC;c++){
        for(unsigned i=6;i<24;++i) {
            Word stripe=Word(0)-Word((c>>(i-6))&1);
            literal[2*i+2]=stripe; literal[2*i+3]=~stripe;
        }
        for(unsigned id=pi+1;id<=m;id++) {
            auto [a,b]=gates[id];
            literal[2*id]=literal[a]&literal[b];
            literal[2*id+1]=~literal[2*id];
        }
        for(unsigned i=0;i<25;i++) table[i*NC+c]=literal[outs[i]];
        total_inputs_checked+=64;
    }
    assert(total_inputs_checked == 16777216);
    ofstream g("aiger.tt",ios::binary);
    g.write(reinterpret_cast<char*>(table.data()), table.size()*sizeof(Word));
    g.close(); require(g.good());
    cout<<"AIGER chunks="<<NC<<" inputs="<<total_inputs_checked<<" bits="<<25*total_inputs_checked<<endl;
}

