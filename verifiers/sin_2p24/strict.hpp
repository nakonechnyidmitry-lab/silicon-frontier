#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>
using namespace std;
using Word=uint64_t;
static_assert(sizeof(Word)==8 && endian::native==endian::little);
constexpr Word stripe[6]={0xaaaaaaaaaaaaaaaaULL,0xccccccccccccccccULL,
  0xf0f0f0f0f0f0f0f0ULL,0xff00ff00ff00ff00ULL,0xffff0000ffff0000ULL,0xffffffff00000000ULL};
struct Node {
    // n = -2 unresolved; -1 primary input. Phase -1 is the empty cover.
    array<int,6> fan{};
    int n=-2, phase=-1;
    Word truth=0;
    unsigned start=0, count=0;
};
struct Cube { array<signed char,6> literals{}; unsigned char used=0; };
struct Net {
    vector<string> input,output;
    vector<int> pi,po,order;
    vector<Node> g;
    vector<Cube> rows;
    void parse(const string &path, bool upstream) {
        ifstream f(path);
        unsigned lineno=0;
        auto check=[&](bool ok, const string &why) {
            if(!ok) throw runtime_error(path+":"+to_string(lineno)+" "+why);
        };
        check(bool(f),"cannot open");
        unordered_map<string,int> ids;
        auto getid=[&](const string &s){
            check(!s.empty() && s[0]!='.' && s.find('\\')==string::npos, "invalid net");
            auto [it,newnet]=ids.emplace(s,(int)ids.size());
            if(newnet) g.emplace_back();
            return it->second;
        };
        bool model=false, ended=false, cont=false, nodes=false;
        int cur=-1; string buf,line; unsigned continued=0, negative=0, repeated=0;
        auto finish=[&](){
            if(cur>=0 && g[cur].phase==0) { g[cur].truth=~g[cur].truth; ++negative; }
            cur=-1;
        };
        while(getline(f,line)){
            ++lineno;
            check(line.find('\0')==string::npos,"NUL in text");
            if(auto p=line.find('#'); p!=string::npos) line.resize(p);
            auto last=line.find_last_not_of(" \t\r");
            if(last==string::npos) continue;
            cont=(line[last]=='\\');
            buf.append(line,0,last+!cont);
            if(cont){ buf+=' '; ++continued; continue; }
            istringstream in(buf); buf.clear();
            string a,b,c; check(bool(in>>a) && !ended,"trailing text");
            if(a.front()=='.') {
                finish();
                if(a==".model") {
                    check(!model && (in>>b) && !(in>>c) && b==(upstream?"top":"sin"),"model");
                    model=true; continue;
                }
                check(model,"missing .model");
                if(a==".inputs" || a==".outputs") {
                    bool inp=a==".inputs";
                    auto &names=inp?input:output; auto &ports=inp?pi:po;
                    check(!nodes && names.empty(),"duplicate/late I/O list");
                    while(in>>b) {
                        int id=getid(b);
                        check(find(ports.begin(),ports.end(),id)==ports.end(),"repeated port");
                        if(inp){ check(g[id].n==-2,"PI redeclared"); g[id].n=-1; }
                        names.push_back(b); ports.push_back(id);
                    }
                    check(!ports.empty(),"empty list");
                } else if(a==".names"){
                    check(pi.size()==24 && po.size()==25,"wrong PI/PO count");
                    nodes=true;
                    vector<int> names;
                    while(in>>b) names.push_back(getid(b));
                    check(!names.empty() && names.size()<=7,"bad arity");
                    cur=names.back(); names.pop_back();
                    Node &h=g[cur]; check(h.n==-2,"multiple drivers");
                    h.n=(int)names.size(); h.start=rows.size();
                    copy(names.begin(),names.end(),h.fan.begin());
                    sort(names.begin(),names.end());
                    repeated+=adjacent_find(names.begin(),names.end())!=names.end();
                } else if(a==".end"){
                    check(nodes && !(in>>b),"invalid .end");
                    ended=true;
                } else check(false,"forbidden directive "+a);
            } else {
                check(cur>=0,"cube outside .names");
                Node &h=g[cur];
                if(h.n==0){ b=a; a.clear(); }
                else check(bool(in>>b),"missing output phase");
                check(!(in>>c) && int(a.size())==h.n && (b=="0"||b=="1"),"invalid cube");
                int ph=b[0]-'0';
                check(h.phase==-1 || h.phase==ph,"mixed phases");
                h.phase=ph;
                Word mask=~Word(0);
                Cube cube;
                for(int j=0;j<h.n;++j){
                    check(a[j]=='0'||a[j]=='1'||a[j]=='-',"invalid literal");
                    if(a[j]=='-') continue;
                    mask &= a[j]=='1'?stripe[j]:~stripe[j];
                    cube.literals[cube.used++]=(a[j]=='1'?j+1:-1-j);
                }
                rows.push_back(cube);
                h.count++; h.truth|=mask;
            }
        }
        check(f.eof() && !cont && ended && cur<0,"missing end or continuation");
        ifstream ports("aig.ports"); string name;
        for(auto &s:input) check(bool(ports>>name)&&name==s,"AIG PI order");
        for(auto &s:output) check(bool(ports>>name)&&name==s,"AIG PO order");
        check(!(ports>>name),"AIG ports left over");
        for(auto &[key,id]:ids) if(g[id].n==-2) check(false,"undriven "+key);
        vector<int> level(g.size()),mark(g.size()), stack;
        for(int v:pi) mark[v]=2;
        // Three-color, iterative postorder over the output cones and then any orphan subgraphs.
        auto visit=[&](int v){
            stack.push_back(v);
            while(!stack.empty()){
                int u=stack.back(); stack.pop_back();
                if(u<0){
                    u=~u; int d=0;
                    for(int j=0;j<g[u].n;++j) {
                        int z=g[u].fan[j]; assert(mark[z]==2); d=max(d,level[z]);
                    }
                    level[u]=d+1; mark[u]=2; order.push_back(u);
                } else if(mark[u]!=2) {
                    check(mark[u]==0,"cycle"); mark[u]=1; stack.push_back(~u);
                    for(int j=0;j<g[u].n;++j) stack.push_back(g[u].fan[j]);
                }
            }
        };
        int depth=0;
        for(int v:po){visit(v);depth=max(depth,level[v]);}
        size_t live=order.size();
        for(int v=0;v<int(g.size());v++) visit(v);
        check(order.size()+24==g.size(),"topology");
        int fan[7]{},bufs=0,invs=0,edges=0,constants=0,unusedPins=0,empty=0;
        map<Word,int> hist;
        for(int v:order){
            auto &h=g[v]; ++fan[h.n]; edges+=h.n; ++hist[h.truth];
            if(h.truth==0 || h.truth==~Word(0)) constants++;
            if(h.n==1 && h.truth==stripe[0]) bufs++;
            if(h.n==1 && h.truth==~stripe[0]) invs++;
            if(!h.count) empty++;
            for(int j=0;j<h.n;++j)
                if(((h.truth^(h.truth>>(1<<j)))&~stripe[j])==0) unusedPins++;
            // Independent local check of each truth bit against explicit cube matching.
            for(int x=0;x<(1<<h.n);x++){
                bool hit=false;
                for(unsigned i=h.start;i<h.start+h.count && !hit;++i){
                    bool match=true;
                    for(int k=0;k<rows[i].used;++k) {
                        int l=rows[i].literals[k];
                        if(bool(x & (1<<(abs(l)-1)))!=(l>0)){match=false;break;}
                    }
                    hit|=match;
                }
                check(((h.truth>>x)&1)==unsigned(hit^(h.phase==0)),"local table mismatch");
            }
        }
        cout<<path<<" ports=24/25 ordered AIGER match; DAG; zero latches; max_fanin=";
        for(int i=6;i>=0;i--) if(fan[i]){cout<<i;break;}
        cout<<" nodes="<<order.size()<<" raw_depth="<<depth<<" dead="<<order.size()-live
            <<" edges="<<edges<<" cubes="<<rows.size()<<" cont="<<continued<<" off_phase="<<negative
            <<" empty="<<empty<<" redundant_pins="<<unusedPins<<" repeated_fanin_nodes="<<repeated<<'\n';
        cout<<"arity0..6:"; for(int x:fan) cout<<" "<<x;
        cout<<" constants="<<constants<<" buffers="<<bufs<<" inverters="<<invs<<" distinct_tables="<<hist.size()<<"\nPO_depth:";
        for(int v:po) cout<<" "<<level[v];
        cout<<endl;
    }
};

