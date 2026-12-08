from TankPullOrdersTest import extract

def movement_options_fixture(source_root):
    source=(source_root/'playerbot/BotMovement.h').read_text(encoding='utf-8')
    return '\nnamespace botmove {\n'+extract(source,'struct MoveOptions')+'\n}\n'

def frozen_fixture(source, skeleton_work_fixture=True):
    prefix="\n#include <memory>\n#include <limits>\n#include <set>\nusing RejectedPoints=std::set<std::pair<float,float>>;\nnamespace combatmovement {struct State {unsigned pointRouteSpline=0,pointRouteMap=0,pointRouteInstance=0;ObjectGuid pointRouteFace{};float pointRouteX=0,pointRouteY=0;};std::map<Player*,State> states;State& StateOf(Player* p){return states[p];}}\nconstexpr float GroundX=-11162.2f,GroundY=-1900.33f,InnerRadius=20,OuterRadius=50,GridStep=M_PI_F/60;\nconstexpr int FirstAngle=1,LastAngle=95;\n"
    prefix+=source[source.index('struct TerraceGrid'):source.index('std::shared_ptr<TerraceGrid const> FrozenGrid(')]
    if skeleton_work_fixture:
        prefix+='\nstruct SkeletonWork {std::vector<Player*> skeletons;struct {float minimum=0;} range;bool Allows(G3D::Vector3 const&,float* = nullptr)const{return true;}};\nSkeletonWork SkeletonWorkingPosition(Player*,Fight const&){return {};}\n'
    return prefix+'\n'.join(extract(source,key) for key in ('bool RetreatingVictim(', 'bool GroundMelee(', 'std::shared_ptr<TerraceGrid const> FrozenGrid(', 'std::shared_ptr<std::vector<G3D::Vector3> const> MeleePoints(', 'int PolarAngle(', 'int EscapeTurn(', 'bool GridPointNear('))
