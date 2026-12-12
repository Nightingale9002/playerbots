#!/usr/bin/env python3
"""Run production Gruul threat/attack gates with explicit world/threat doubles.

Does not simulate native threat generation, MD charges, navigation or a fight.
Native attack/swing integration is checked from source, not executed here.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
from MaulgarCombatPolicyTest import block


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir',type=Path)
    args=parser.parse_args()
    root=Path(__file__).resolve().parents[1]
    out=args.output_dir or Path(tempfile.mkdtemp(prefix='gruul-threat-'))
    out.mkdir(parents=True,exist_ok=True)
    manifest=[]
    def take(path,marker):
        body=block((root/path).read_text(encoding='utf-8-sig'),marker)
        manifest.append(dict(file=path,symbol=marker,sha256=hashlib.sha256(body.encode()).hexdigest()))
        return body
    source='playerbot/GruulStrategy.cpp'
    pieces={name:take(source,marker) for name,marker in {
        'ELIGIBLE':'bool Eligible(', 'SCOPE':'Key Scope(', 'RESOLVE':'Player* Resolve(',
        'IN_PROGRESS':'bool InProgress(', 'ENTRANCE_GATE':'GameObject const* EntranceGate(',
        'GATE':'GameObject const* ClosedGate(', 'OUTSIDE':'bool OutsideGate(',
        'CLEAR_GATE':'bool ClearOfGate(', 'RAID_INSIDE':'bool RaidInside(', 'ENTRANCE_READY':'bool EntranceReady(',
        'IN_ROOM':'Player* ResolveInRoom(', 'WAIT_AT_GATE':'bool WaitAtClosedGate(', 'MANUAL_OPENING':'bool ManualOpening(',
        'FIND':'State* Find(', 'MAIN':'Player* Main(', 'OFF':'Player* Off(', 'THREAT':'bool ThreatHold(',
        'REFRESH':'void RefreshTankRoles(', 'ACQUIRING':'bool AcquiringMain(', 'DRIVE':'void DriveMain(',
        'PATIENT':'Player* FullHealthPatient('
    }.items()}
    for name,marker in {'CONTROLLER':'inline Player* Controller(', 'ATTACK':'inline bool AllowsAttack('}.items():
        pieces[name]=take('playerbot/TargetCastAdmission.h',marker)
    native=(root.parents[1]/'game/Entities/Unit.cpp').read_text(encoding='utf-8-sig')
    for marker in ('bool Unit::UpdateMeleeAttackingState(', 'bool Unit::Attack('):
        assert '!BotAttackGateProvider()(this, victim)' in block(native,marker), marker
    assert 'Unit::BotAttackGateProvider() = &ai::targetadmission::AllowsAttack;' in (root/'playerbot/PlayerbotAI.cpp').read_text(encoding='utf-8-sig')
    tick=take(source,'bool Tick(')
    assert tick.index('RefreshTankRoles(bot,*s);')<tick.index('if(Controlled(bot))')
    assert 'if(bot==mainTank && !InHazard(bot,*s))DriveMain(' in tick
    generated=Path(__file__).with_suffix('.in.cpp').read_text(encoding='utf-8')
    for name,body in pieces.items():
        generated=generated.replace('@'+name+'@',body)
    update=take('playerbot/PlayerbotAI.cpp','void ai::dpsfsm::Update(')
    assert update.index('if (ai::gruul::WaitAtClosedGate(ai))')<update.index('BeginFrame(ai);')
    damage_gate='spread::BossDamagePending({target->GetPositionX(),target->GetPositionY(),target->GetPositionZ()},\n                {s->center.x,s->center.y,s->center.z})'
    assert damage_gate in generated
    candidates={
        'production':generated,
        'negative_ignore_manual_mt':generated.replace('if(Player* tank=ResolveInRoom(scope,state.duties.manualMainTank,gate);tank && tank->IsAlive())return tank;', ''),
        'negative_ignore_gate':generated.replace('return gate && player->GetPositionX()<gate->GetPositionX();', 'return false;'),
        'negative_wait_at_open_gate':generated.replace('gate && gate->GetGoState()==GO_STATE_READY?gate:nullptr', 'gate'),
        'negative_allow_pull_with_member_outside':generated.replace(' || !ClearOfGate(player,gate)', ''),
        'negative_allow_attack_while_staging':generated.replace('if(s->stageEntrance && !target->IsInCombat() && !ManualOpening(bot,target))','if(false)'),
        'negative_auto_attack_bypass':generated.replace('if(bot && gruul::ThreatHold(bot,target,gruulHold) && gruulHold)return false;', ''),
        'negative_md_exemption':generated.replace('if(actor==main && main)return true;', 'if(actor!=bot || (actor==main && main))return true;'),
        'negative_fixed_main':generated.replace(pieces['MAIN'], 'Player* Main(Player* scope,State const& state) {\nGameObject const* gate=ClosedGate(scope);\n'+pieces['MAIN'][pieces['MAIN'].index('for(unsigned slot:'):]),
        'negative_wrong_second_tank':generated.replace(pieces['OFF'],pieces['OFF'].replace('{0u,1u,2u}','{1u,2u,0u}')),
        'negative_stale_carry':generated.replace('bot!=main || AcquiringMain(bot,boss,s)','AcquiringMain(bot,boss,s)'),
        'negative_old_carry_owner':generated.replace('tankcarry::Stop(previous,ai::combatmovement::StateOf(previous).bossCarry,MovementOwner::BossMechanic);',''),
        'negative_old_damage_radius':generated.replace(damage_gate,
            '(std::hypot(target->GetPositionX()-s->center.x,target->GetPositionY()-s->center.y)>0.5f)'),
        'negative_hold_while_moving':generated.replace(damage_gate,
            '('+damage_gate+' || (target->IsMoving() && !target->movespline->Finalized()))'),
    }
    results={}
    for name,code in candidates.items():
        cpp=out/(name+'.cpp');binary=out/name;cpp.write_text(code,encoding='utf-8')
        build=subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-pie','-no-pie','-I'+str(root),'-I'+str(root.parents[1]),str(cpp),'-o',str(binary)],capture_output=True,text=True)
        (out/(name+'.compile.log')).write_text(build.stdout+build.stderr,encoding='utf-8')
        if build.returncode:raise RuntimeError(build.stderr[-6000:])
        run=subprocess.run([str(binary)],capture_output=True,text=True)
        results[name]=dict(returncode=run.returncode,output=(run.stdout+run.stderr).strip())
        assert (run.returncode==0)==(name=='production'),(name,results[name])
    receipt=dict(passed=True,sources=manifest,native_wiring_source_checks=True,results=results)
    (out/'REGRESSION.json').write_text(json.dumps(receipt,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(dict(passed=True,results=results)))


if __name__=='__main__':main()
