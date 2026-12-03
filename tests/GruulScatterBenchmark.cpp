// Deterministic endpoint-planning benchmark. Synthetic native-route admission;
// no claim about real mmaps, spell timing, healing or in-game survival.
#include "playerbot/GruulScatter.h"
#ifdef GRUUL_BASELINE
#include "baseline.h"
#endif
#include <chrono>
#include <cstdio>
#include <random>
#include <string>
#include <vector>
using namespace ai::gruul::scatter;
struct Input {unsigned family=0,id=0;Plan plan;std::array<Point,25> witness{};bool feasible=false;};
struct Metrics {unsigned deaths=0;float damage=0;};
template<class P> Metrics Result(P const& p){Metrics m;for(unsigned i=0;i<p.count;++i){float hit=std::max(0.0f,p.damage[i]-p.actors[i].absorb);m.damage+=hit;m.deaths+=hit+p.actors[i].reserve>=p.actors[i].health;}return m;}
bool Admit(Input const& in,unsigned i,Point& point){
 if(in.family==5 && i<4)return false; // a blocked high-risk window
 if(in.family==6){point.y=std::clamp(point.y,-10.0f,10.0f);point.z=0;} // projected native endpoint
 if(in.family==7 && point.x>12 && point.y>0)return false; // blocked directions
 return true;
}
template<class P> P Copy(Plan const& from){P p;p.count=from.count;for(unsigned i=0;i<p.count;++i){auto const& a=from.actors[i];auto& b=p.actors[i];b.point={a.point.x,a.point.y,a.point.z};b.health=a.health;b.absorb=a.absorb;b.reserve=a.reserve;b.reach=a.reach;b.distance=a.distance;b.movable=a.movable;b.emitter=a.emitter;for(unsigned j=0;j<p.count;++j)p.base[i][j]=from.base[i][j];}return p;}
template<class P,bool modern> void Run(Input const& in,char const* name){
 P p=Copy<P>(in.plan);p.Snapshot();auto before=Result(p);unsigned pairs=0,probes=0,calls=0,maxPairs=0;
 double us=0,maxUs=0;
 for(unsigned batch=0;batch<20;++batch){
  if constexpr(modern)if(!p.HasWork())break;
  auto start=std::chrono::steady_clock::now();p.Snapshot();unsigned native=0;
  std::array<decltype(p.actors[0].point),25> old{};for(unsigned i=0;i<p.count;++i)old[i]=p.actors[i].point;
  auto make=[&](unsigned i){using V=decltype(p.actors[0].point);std::array<V,6> points{};auto a=p.actors[i];float angle=std::atan2(a.point.y,a.point.x)+(modern?i*2.39996323f:0);float distance=modern?a.distance:std::min(12.0f,a.distance);
   for(unsigned k=0;k<6;++k)points[k]={a.point.x+distance*std::cos(angle+k*1.047197551f),a.point.y+distance*std::sin(angle+k*1.047197551f),a.point.z};return points;};
  auto validate=[&](unsigned i,auto& v){if(native>=4)return false;++native;Point point{v.x,v.y,v.z};bool ok=Admit(in,i,point);v={point.x,point.y,point.z};return ok;};
  if constexpr(modern)p.Improve(make,validate,(batch*4)%p.count);else p.Improve(make,validate);
  double elapsed=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();us+=elapsed;maxUs=std::max(maxUs,elapsed);pairs+=p.pairs;maxPairs=std::max(maxPairs,p.pairs);probes+=native;++calls;
  for(unsigned i=0;i<p.count;++i)if(p.moved[i]){float dx=p.actors[i].point.x-old[i].x,dy=p.actors[i].point.y-old[i].y,dz=p.actors[i].point.z-old[i].z;float spent=std::sqrt(dx*dx+dy*dy+dz*dz);p.actors[i].distance=std::max(0.0f,p.actors[i].distance-spent);}
 }
 p.Snapshot();auto after=Result(p);
 std::printf("%s,%u,%u,%u,%u,%.3f,%.3f,%u,%u,%u,%.3f,%.3f,%u,%u\n",name,in.id,in.family,before.deaths,after.deaths,before.damage,after.damage,pairs,probes,calls,us,maxUs,maxPairs,unsigned(in.feasible));
}
std::vector<Input> Generate(){std::mt19937 rng(20261203);std::uniform_real_distribution<float> unit(0,1);std::vector<Input> all;
 for(unsigned family=0;family<8;++family)for(unsigned n=0;n<100;++n){Input in;in.family=family;in.id=family*100+n;in.plan.count=25;
  for(unsigned i=0;i<25;++i){auto& a=in.plan.actors[i];float spacing=family==0?22:8;
   a.point={(int(i%5)-2)*spacing+(unit(rng)-.5f)*.2f,(int(i/5)-2)*spacing+(unit(rng)-.5f)*.2f,0};
   a.health=family==3?3500+unit(rng)*4500:9000+unit(rng)*6000;a.absorb=unit(rng)*1500;a.distance=14;a.movable=!(family==4&&i%5==0);
   if(family==2){a.point.x*=.5f;a.point.y*=.5f;}if(family==5&&i<4)a.health=1000;
   if(family==6)a.point.y=std::clamp(a.point.y,-8.0f,8.0f);
   for(unsigned j=0;j<25;++j)in.plan.base[i][j]=3500+unit(rng)*3500;
  }
  // A feasible witness inside a 46 yd radius: expand a 12 yd lattice to
  // 16 yd. Even the corner actors walk only 11.32 yd of their 14 yd budget.
  if(family==1){in.feasible=true;for(unsigned i=0;i<25;++i){auto& a=in.plan.actors[i];a.point={float(int(i%5)-2)*12,float(int(i/5)-2)*12,0};a.health=9000;a.absorb=0;in.witness[i]={float(int(i%5)-2)*16,float(int(i/5)-2)*16,0};}}
  if(family==0)in.feasible=true;
  if(in.feasible){auto witness=in.plan;for(unsigned i=0;i<25;++i)if(family==1)witness.actors[i].point=in.witness[i];witness.Snapshot();if(Result(witness).deaths)std::abort();}
  all.push_back(in);
 }return all;
}
int main(){std::puts("algorithm,id,family,initial_deaths,deaths,initial_damage,damage,pairs,probes,batches,us,max_batch_us,max_pairs,known_feasible");
 for(auto const& in:Generate()){
  Run<Plan,true>(in,"new");
#ifdef GRUUL_BASELINE
  Run<baseline::Plan,false>(in,"old");
#endif
 }
}
