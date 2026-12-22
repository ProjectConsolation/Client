#include <std_include.hpp>
#include <loader/component_loader.hpp>
#include <component/engine/zones/fastfiles.hpp>
#include <component/utils/scheduler.hpp>
#include "warmup_layout.hpp"

namespace warmup_layout
{
    class component final : public component_interface
    {
    public:
        void post_load() override
        {
            // Revisit assets after map/DB reloads; apply() is layout-gated and
            // idempotent. No draw hook, timer replacement or controller edits.
            scheduler::loop([]
            {
                fastfiles::enum_assets(game::ASSET_TYPE_MENU, [](game::XAssetHeader asset)
                {
                    apply(asset.menu);
                }, false);
            }, scheduler::pipeline::main, 250ms);
        }
    };
}
REGISTER_COMPONENT(warmup_layout::component)
