#include "playerbot/CombatCooldownPolicy.h"
#include "playerbot/strategy/EmergencyFsmPolicy.h"
#include <cassert>
#include <iostream>
#include <random>

using namespace ai::combatcooldowns::policy;
unsigned checks=0;
void Check(bool ok) { ++checks; assert(ok); }
bool Near(double a,double b,double tolerance=1e-6) { return std::abs(a-b)<tolerance; }

// Independent small-step oracle: ordinary output stops at the real threat cap.
double NumericFinish(Fight f)
{
    double time=0;
    double const dt=.001;
    while(f.health>.001 && time<400)
    {
        double const others=std::max(0.0,f.teamDps-f.ownDps);
        double const residualD=std::min(f.ownDps,f.residualDps);
        double const residualQ=std::min(f.ownTps,f.residualTps);
        double fraction=1;
        if(f.controlled && f.ownTps>residualQ)
            fraction=std::max(0.0,std::min(1.0,(f.hold*(f.tank+f.tankTps*dt)-f.mine-residualQ*dt)/((f.ownTps-residualQ)*dt)));
        else if(f.controlled && f.ownTps>0 && f.mine+f.ownTps*dt>f.hold*(f.tank+f.tankTps*dt))fraction=0;
        f.health-=(others+residualD+(f.ownDps-residualD)*fraction)*dt;
        f.mine+=(residualQ+(f.ownTps-residualQ)*fraction)*dt;f.tank+=f.tankTps*dt;time+=dt;
    }
    return f.health>.001 ? std::numeric_limits<double>::infinity() : time;
}
int main()
{
    Fight f;
    f.valid=true;f.health=300000;f.teamDps=10000;f.ownDps=1500;
    f.tank=30000;f.mine=20000;f.tankTps=1000;f.ownTps=1500;
    auto p=Predict(f);
    Check(Near(p.remaining,30));Check(Near(p.ownDamage,45000));
    Check(Near(p.margin,10000));Check(Near(p.deficit,5000));Check(Near(p.hit,20));
    Relief shatter{true,.5,0,0};
    Check(!ReliefDue(f,shatter)); // Save the single large card while ordinary output fits.
    Fight late=After(f,Advance(f,18.5));
    Check(ReliefDue(late,shatter));
    shatter.available=false;Check(!ReliefDue(late,shatter));
    shatter.available=true;
    Fight trash=f;trash.health=10000;
    Check(Near(Predict(trash).deficit,0));Check(!ReliefDue(trash,shatter));
    Burst veins{.20,20,0,.5};
    Check(!BurstAllowed(trash,veins)); // Cannot cash in half of a timed burst.
    Fight longFight=f;longFight.health=3000000;longFight.tank=300000;
    Check(BurstAllowed(longFight,veins));
    Fight blocked=longFight;blocked.mine=blocked.tank;
    Check(!BurstAllowed(blocked,veins,shatter)); // Future relief never licenses the first unsafe attack.
    Fight noTank=longFight;noTank.tank=0;Check(!BurstAllowed(noTank,veins));
    Fight solo=longFight;solo.controlled=false;solo.teamDps=solo.ownDps;
    Check(BurstAllowed(solo,veins));
    Check(!BurstAllowed(Fight{},veins));
    Fight window=longFight;window.tank=window.mine+8000;
    Check(Predict(window).margin>window.ownTps*(1+veins.gain)*window.action);
    Check(!BurstAllowed(window,veins)); // First GCD fits, but the full 20 seconds do not.
    Check(BurstAllowed(window,veins,shatter)); // One ready relief safely connects both segments.
    Relief spentShatter=shatter;spentShatter.available=false;
    Check(!BurstAllowed(window,veins,spentShatter));
    window.tank=window.mine+16000;Check(BurstAllowed(window,veins));
    window.nextThreat=20000;Check(!BurstAllowed(window,veins));
    window.nextThreat=0;
    Burst fifteen{.2,15,0,.5};window.tank=window.mine+12000;
    Check(BurstAllowed(window,fifteen));
    window.tank-=1;Check(!BurstAllowed(window,fifteen));
    Fight dying=late;dying.health=2000;Relief invis{true,0,5,0};
    Check(!ReliefDue(dying,invis)); // Do not spend longer fading than the fight lasts.
    Fight mage=late;mage.health=1000000;mage.ownTps=4000;
    Check(ReliefDue(mage,invis));
    Check(!CanLeaveBlock(blocked,1.5));
    Fight recovered=After(blocked,Advance(blocked,10,1,true));
    Check(Near(recovered.mine,blocked.mine)); // Ice Block is NOT a threat wipe.
    Check(CanLeaveBlock(recovered,1.5)); // Cancel before full duration once a cast fits.
    Check(!CanLeaveBlock(blocked,0)); // Immediate cancel cannot invent headroom.
    Fight dotPause=blocked;dotPause.residualDps=300;dotPause.residualTps=400;
    auto const residual=Advance(dotPause,5,1,true);
    Check(Near(residual.mine,blocked.mine+2000));Check(Near(residual.damage,1500));
    Check(Near(blocked.health-residual.health,(dotPause.teamDps-dotPause.ownDps+300)*5));
    dotPause.tankTps=0;
    auto const ordinaryDot=Advance(dotPause,5);
    Check(Near(ordinaryDot.mine,blocked.mine+2000));Check(Near(ordinaryDot.damage,1500));
    Fight zero=f;zero.tankTps=0;zero.tank=zero.mine;
    Check(std::isinf(Predict(Fight{f}).hit)==false);
    Check(std::isfinite(Finish(zero))); // Team still kills while this bot waits.
    zero.teamDps=zero.ownDps;Check(std::isinf(Finish(zero)));

    // Target-local sampling, threat drops, healing and clock rollover.
    Rates a,b;
    Fight initial=f;initial.health=400000;initial.mine=10000;initial.tank=20000;
    Check(!Observe(initial,a,1000).valid);
    Observe(initial,b,1000);
    a.damage=3000;a.periodic=600;
    Fight sample=initial;sample.health-=20000;sample.mine+=3000;sample.tank+=2000;
    auto rate=Observe(sample,a,3000);
    Check(rate.valid && Near(rate.teamDps,10000) && Near(rate.ownDps,1500));
    Check(Near(rate.ownTps,1500) && Near(rate.tankTps,1000));
    Check(!Observe(initial,b,3000).valid); // Damage on A never becomes damage on B.
    sample.mine=100;sample.tank+=2000;sample.health-=20000;
    rate=Observe(sample,a,5000);Check(Near(rate.ownTps,1500));
    sample.health+=50000;sample.mine=1000;sample.tank+=2000;
    rate=Observe(sample,a,7000);Check(Near(rate.teamDps,10000));
    Rates wrap;Observe(initial,wrap,0xfffffc00u);wrap.damage=3000;
    rate=Observe(Fight{f},wrap,0x400u);Check(wrap.at==0x400u);

    // Every TBC class has the same explicit classification independent of spec.
    for(auto const* name:{"arcane power","icy veins","combustion","bestial wrath","rapid fire",
        "death wish","recklessness","adrenaline rush","cold blood","blade flurry","avenging wrath",
        "elemental mastery","heroism","bloodlust","force of nature","blood fury","berserking"})
        Check(Classify(name).kind==Kind::Burst);
    for(auto const* name:{"shadowfiend","innervate","shamanistic rage","inner focus","nature's swiftness","evocation"})
        Check(Classify(name).kind==Kind::Resource);
    Check(Classify("feign death").kind==Kind::MinorRelief);
    Check(Classify("fade").kind==Kind::MinorRelief);
    Check(Classify("soulshatter").kind==Kind::MajorRelief);
    Check(Classify("invisibility").kind==Kind::MajorRelief);
    Check(Classify("vanish").kind==Kind::MajorRelief);
    Check(Classify("ice block").kind==Kind::Immunity);
    Check(Classify("cold snap").kind==Kind::Reset);
    Check(Classify("frostbolt").kind==Kind::Ordinary);
    Check(Classify("shield wall").kind==Kind::Ordinary);

    using namespace ai::dpsfsm::policy;
    EmergencyInput emergency;emergency.inCombat=true;emergency.role=EmergencyClass::Mage;
    emergency.plannedColdSnap=true;
    Check(PlanEmergency(emergency).skills[0]==EmergencySkill::ColdSnap);
    emergency.plannedColdSnap=false;emergency.plannedIceBlock=true;
    Check(PlanEmergency(emergency).skills[0]==EmergencySkill::IceBlock);
    emergency.lowHealth=true;Check(PlanEmergency(emergency).count==1);
    emergency=EmergencyInput{};emergency.inCombat=true;emergency.role=EmergencyClass::Hunter;
    emergency.plannedReadiness=true;Check(PlanEmergency(emergency).skills[0]==EmergencySkill::Readiness);
    emergency.role=EmergencyClass::Rogue;emergency.plannedReadiness=false;emergency.plannedPreparation=true;
    Check(PlanEmergency(emergency).skills[0]==EmergencySkill::Preparation);

    // Differential validation covers initial over-threat, no tank growth,
    // throttling, solo fights, and non-default hold percentages.
    std::mt19937 rng(12345);
    for(unsigned i=0;i<240;++i)
    {
        Fight t=f;t.health=20000+rng()%100000;t.teamDps=5000+rng()%10000;
        t.ownDps=500+rng()%4000;t.tankTps=rng()%3000;t.ownTps=500+rng()%5000;
        t.mine=rng()%50000;t.tank=rng()%50000;t.hold=.8+double(rng()%41)/100;t.controlled=(i%5)!=0;
        if(i%3==0){t.residualDps=t.ownDps*.3;t.residualTps=t.ownTps*.3;}
        double const exact=Finish(t), oracle=NumericFinish(t);
        Check((std::isinf(exact)&&std::isinf(oracle)) || Near(exact,oracle,.004));
        for(double duration:{1.5,5.,20.,40.})
        {
            auto const s=Advance(t,duration);
            Check(s.damage>=0 && s.health>=0 && s.seconds<=duration+.0001);
            Check(Near(t.health-s.health,s.damage+std::max(0.,t.teamDps-t.ownDps)*s.seconds,.0001));
        }
    }
    std::cout<<"CombatCooldownPolicy: "<<checks<<" checks passed\n";
}
