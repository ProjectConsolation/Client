#include "../src/component/engine/zones/dlc_zone_policy.hpp"
#include "../src/component/engine/zones/map_audio_policy.hpp"
#include <cassert>
#include <cstdio>
#include <string>
#include <initializer_list>

int main()
{
    using namespace fastfiles::dlc;
    for (const auto map : {"mp_bags", "mp_canals", "mp_cistern", "mp_dam"})
    {
        assert(!requires_shared_assets(map));
        assert(!requires_shared_assets(std::string(map) + "_load"));
        assert(is_dlc_map(map));
        assert(is_dlc_map(std::string(map) + "_load"));
        assert(allows_image_archive("csl_dlc01.iwd", map));
        assert(allows_image_archive("csl_dlc01.iwd", std::string(map) + "_load"));
        assert(!allows_image_entry("csl_dlc01.iwd", "images/*lightmap.iwi"));
        assert(fastfiles::map_audio::companion_name(map) == std::string(map) + "_audio");
    }
    assert(!requires_shared_assets("mp_ecohotel"));
    assert(!requires_shared_assets("mp_barge_load"));
    assert(!requires_shared_assets("mp_unknown"));
    assert(!requires_shared_assets("mp_shipment"));
    assert(!requires_shared_assets("mp_shipment_load"));
    using fastfiles::map_audio::companion_name;
    assert(companion_name("mp_shipment") == "mp_shipment_audio");
    assert(companion_name("mp_future_custom") == "mp_future_custom_audio");
    assert(companion_name("mp_shipment_load").empty());
    assert(companion_name("mp_shipment_audio").empty());
    assert(companion_name("mp_../bad").empty());
    assert(companion_name("common_mp").empty());
    assert(companion_name("mp_").empty());
    assert(companion_name(std::string(58, 'a')).empty());
    assert(!is_dlc_map("mp_shipment"));
    assert(!allows_image_archive("csl_dlc01.iwd", "mp_shipment"));
    assert(!allows_image_archive("csl_canals.iwd", "mp_shipment"));
    assert(allows_image_archive("csl_dlc01.iwd", "mp_canals"));
    assert(!is_dlc_map("mp_canals_extra"));
    assert(!requires_shared_assets("mp_canals_extra"));
    assert(!allows_image_archive("csl_dlc01.iwd", "mp_canals_extra"));
    assert(allows_image_archive("csl_canals.iwd", "mp_canals_load"));
    assert(!allows_image_archive("csl_canals.iwd", "mp_dam_load"));
    assert(donor_free_flags == 0x40 && donor_alloc_flags == 0x50);
    std::puts("Converted-map shared asset policy tests passed");
}
