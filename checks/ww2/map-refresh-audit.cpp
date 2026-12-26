// Renderer cache audit. Failures are findings, not expected-pass regressions.
#include "sdl3/engine.hpp"
#include "core/data_path.hpp"
#include <iostream>
#include <memory>
#include <stdexcept>
using namespace ww2;
int main(int argc, char** argv) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) return 2;
    auto engine = std::make_unique<WarWindEngine>(resolve_game_data_path(argc, argv), std::nullopt);
    if (!engine->start_mission(13, true)) return 2;
    auto& w = *engine->world;
    w.world_draws.clear(); w.shots.fill(Shot{}); w.drawn_shots.clear(); w.drawn_beams.clear();
    std::unordered_set<int32_t> visible;
    for (int i=0;i<4096;++i) visible.insert(i);
    auto make_renderer = [&]() {
        return std::make_unique<WorldRenderer>(engine->data_dir, engine->exe_data, engine->res001, engine->res008);
    };
    auto render = [&](WorldRenderer& r, int tick=0) {
        Canvas8 out(640,480);
        r.render_world(out,w,0,0,visible,tick,0,std::nullopt,{0,0});
        return out.pixels;
    };
    int passes=0, failures=0;
    auto check=[&](bool ok,const std::string& label) {
        std::cout<<(ok?"PASS ":"FAIL ")<<label<<'\n';
        if(ok) ++passes; else ++failures;
    };
    auto bytes=w.map.bytes();
    auto put=[&](std::vector<uint8_t>& data,int cell,int value) {
        for(int j=0;j<4;++j) data[8725+6*cell+j]=static_cast<uint32_t>(value)>>(8*j);
    };
    // Clean visible patch so adjacent sprites cannot hide the tested cell.
    for(int y=0;y<24;++y) for(int x=0;x<26;++x) put(bytes,128*y+x,0x172);
    int cell=8+8*128;
    for(auto [from,to] : {std::pair{0,25}, {25,0}, {0,0x98}, {0x98,0x172},
                         {0x172,0x3f}, {0x3f,0x3c}, {0xac,0x172},
                         {0x172,0xac}, {0xfc,0x172}, {36,0x172}}) {
        auto before=bytes,after=bytes; put(before,cell,from);put(after,cell,to);
        auto warm=make_renderer(),cold=make_renderer();
        warm->bake_terrain(before);cold->bake_terrain(after);
        auto initial=render(*warm);
        w.scenery_changes[cell]=to;
        auto actual=render(*warm),expected=render(*cold);
        check(initial!=expected,"fixture visible scenery "+std::to_string(from)+" -> "+std::to_string(to));
        check(actual==expected,"live scenery refresh "+std::to_string(from)+" -> "+std::to_string(to));
        w.scenery_changes.erase(cell);
    }
    auto warm=make_renderer(),cold=make_renderer();
    warm->bake_terrain(bytes);cold->bake_terrain(bytes);
    auto empty=render(*warm);
    // All entity-category values traverse this same queue. This deliberately
    // tests the renderer interface, not the original simulation's category logic.
    int32_t bank=static_cast<int32_t>(0x80010293u);
    for(int category=1;category<=9;++category) {
        w.world_draws={{WorldSubmission::Kind::Sprite,0,{bank,0,0,0,0,10,0,category,0,1}}};
        auto first=render(*warm);
        check(first!=empty,"category "+std::to_string(category)+" sprite visible");
        for(int change=0;change<3;++change) {
            auto& a=w.world_draws[0].args;
            if(change==0) a[2]+=48;
            if(change==1) a[1]=4;
            if(change==2) a[4]=8;
            auto next=render(*warm);
            check(next==render(*cold) && next!=first,"category "+std::to_string(category)+" move/frame/blend "+std::to_string(change));
            first=next;
        }
        w.world_draws.clear();
        check(render(*warm)==empty,"category "+std::to_string(category)+" removal");
    }
    w.drawn_beams={{100,100,200,180,77,1}};
    check(render(*warm)!=empty,"beam appears");
    w.drawn_beams.clear();check(render(*warm)==empty,"beam removal");
    Shot shot;shot.cls=3;shot.kind=bank;shot.x=151;shot.y=75;shot.shooter=1;
    w.drawn_shots={shot}; auto shot_image=render(*warm);
    check(shot_image!=empty,"projectile appears");
    w.drawn_shots[0].anim=4;
    check(render(*warm)!=shot_image && render(*warm)==render(*cold),"projectile animation refresh");
    w.drawn_shots.clear();check(render(*warm)==empty,"projectile removal");
    auto bright=render(*warm);visible.clear();auto dark=render(*warm);
    check(bright!=dark,"fog applied");
    for(int i=0;i<4096;++i)visible.insert(i);
    check(render(*warm)==bright,"fog removed");
    auto before=bytes,after=bytes;put(before,cell,0);put(after,cell,25);
    warm->bake_terrain(before);cold->bake_terrain(after);w.scenery_changes[cell]=25;
    Canvas8 mini1(640,480),mini2(640,480);
    warm->render_minimap(mini1,w,0,0,visible,visible,0,false,false);
    cold->render_minimap(mini2,w,0,0,visible,visible,0,false,false);
    check(mini1.pixels==mini2.pixels,"minimap harvested-resource refresh");
    std::cout<<"Audit: "<<passes<<" passed, "<<failures<<" failed. Not an original-game parity test.\n";
    return failures?1:0;
}
