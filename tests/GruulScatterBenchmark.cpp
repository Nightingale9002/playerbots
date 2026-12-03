#include "GruulScatterFixture.h"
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
int main(){std::puts("algorithm,id,family,initial_deaths,deaths,initial_damage,damage,pairs,probes,batches,us,max_batch_us,max_pairs,known_feasible");
 for(auto const& in:Generate()){
  Run<Plan,true>(in,"new");
#ifdef GRUUL_BASELINE
  Run<baseline::Plan,false>(in,"old");
#endif
 }
}
