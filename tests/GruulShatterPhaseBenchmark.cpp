// Offline 4-second continuous movement model: 50 ms native-admission budget,
// four slow stages, fixed humans, blocked/projected synthetic paths. Real mmap,
// spell/AI latency and healing are outside this model.
#include "GruulScatterFixture.h"
#include <cassert>
#include <cstdlib>
template<class P,bool modern> void Timed(Input const& in,char const* name){
 auto initial=Copy<P>(in.plan);initial.Snapshot();auto before=Result(initial);std::array<Point,25> actual{},goal{},proposed{};std::array<bool,25> moving{},available{};
 for(unsigned i=0;i<25;++i)actual[i]=in.plan.actors[i].point;
 Budget budget;budget.Build(0,7,1);std::array<bool,25> made{};unsigned cursor=0,pairs=0,probes=0,calls=0,maxPairs=0;double us=0,maxUs=0;
 for(unsigned now=0;now<=4000;now+=50){
  float speed=7*std::max(0.0f,.8f-.2f*unsigned((now?now-1:0)/1000));
  if(now)for(unsigned i=0;i<25;++i)if(moving[i]){float d=Distance(actual[i],goal[i]),step=speed*.05f;if(d<=step){actual[i]=goal[i];moving[i]=false;}else{float f=step/d;actual[i]={actual[i].x+(goal[i].x-actual[i].x)*f,actual[i].y+(goal[i].y-actual[i].y)*f,actual[i].z+(goal[i].z-actual[i].z)*f};}}
  P p=initial;for(unsigned i=0;i<25;++i){p.actors[i].point={actual[i].x,actual[i].y,actual[i].z};p.actors[i].distance=budget.Remaining(now);p.actors[i].movable=in.plan.actors[i].movable;
   if(moving[i]&&Distance(actual[i],goal[i])<=budget.Remaining(now)+.01f){p.actors[i].point={goal[i].x,goal[i].y,goal[i].z};p.actors[i].movable=Distance(actual[i],goal[i])<=.75f;}}
  if(!p.HasWork())continue;
  auto start=std::chrono::steady_clock::now();p.Snapshot();unsigned native=0,work=0;std::array<Point,25> pending{};
  auto validate=[&](unsigned i,auto& v){if(p.moved[i]||native>=4)return false;++native;Point point{v.x,v.y,v.z};if(!Admit(in,i,point))return false;float d=Distance(actual[i],point),left=budget.Remaining(now);if(d>left){float f=left/d;point={actual[i].x+(point.x-actual[i].x)*f,actual[i].y+(point.y-actual[i].y)*f,actual[i].z+(point.z-actual[i].z)*f};}v={point.x,point.y,point.z};pending[i]=point;return true;};
  if constexpr(modern){
   Plan fresh=p;bool generate=false;for(unsigned i=0;i<25;++i){fresh.actors[i].movable=p.actors[i].movable&&p.actors[i].distance>.1f&&!made[i];generate|=fresh.actors[i].movable;}
   if(generate){auto proposal=fresh.Propose();work+=proposal.pairs;for(unsigned i=0;i<25;++i)if(fresh.actors[i].movable){made[i]=true;available[i]=proposal.moved[i];proposed[i]=proposal.actors[i].point;}}
   std::array<unsigned,4> ids{};std::array<Point,4> ends{};unsigned size=0,tried=0;
   for(unsigned offset=0;offset<p.count&&tried<4;++offset){unsigned i=(cursor+offset)%p.count;if(!p.actors[i].movable||p.actors[i].distance<=.1f)continue;++tried;if(!available[i])continue;available[i]=false;Point point=proposed[i];if(validate(i,point)){ids[size]=i;ends[size++]=point;}}
   p.CommitBatch(ids,ends,size);
  }
  if(native<4){auto make=[&](unsigned i){using V=decltype(p.actors[i].point);std::array<V,6> pts{};auto a=p.actors[i];float angle=std::atan2(a.point.y,a.point.x)+i*2.39996323f;for(unsigned k=0;k<6;++k)pts[k]={a.point.x+a.distance*std::cos(angle+k*1.047197551f),a.point.y+a.distance*std::sin(angle+k*1.047197551f),a.point.z};return pts;};p.Improve(make,validate,cursor);}
  assert(native<=4);cursor=(cursor+4)%p.count;
  for(unsigned i=0;i<25;++i)if(p.moved[i]){goal[i]={p.actors[i].point.x,p.actors[i].point.y,p.actors[i].point.z};assert(in.plan.actors[i].movable);assert(Distance(goal[i],pending[i])<=.01f);assert(Distance(goal[i],actual[i])<=budget.Remaining(now)+.001f);moving[i]=true;}
  work+=p.pairs;double elapsed=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();us+=elapsed;maxUs=std::max(maxUs,elapsed);pairs+=work;maxPairs=std::max(maxPairs,work);probes+=native;++calls;
 }
 for(unsigned i=0;i<25;++i){if(!in.plan.actors[i].movable)assert(Distance(actual[i],in.plan.actors[i].point)==0);initial.actors[i].point={actual[i].x,actual[i].y,actual[i].z};}initial.Snapshot();auto after=Result(initial);
 std::printf("%s,%u,%u,%u,%u,%.3f,%.3f,%u,%u,%u,%.3f,%.3f,%u,%u\n",name,in.id,in.family,before.deaths,after.deaths,before.damage,after.damage,pairs,probes,calls,us,maxUs,maxPairs,unsigned(in.feasible));
}

int main(int argc,char** argv){
 unsigned seed=argc>1?unsigned(std::strtoul(argv[1],nullptr,10)):20261203;
 std::puts("algorithm,id,family,initial_deaths,deaths,initial_damage,damage,pairs,probes,batches,us,max_batch_us,max_pairs,known_feasible");
 for(auto const& in:Generate(seed)){
  Timed<Plan,true>(in,"new");
#ifdef GRUUL_BASELINE
  Timed<baseline::Plan,false>(in,"old");
#endif
 }
}
