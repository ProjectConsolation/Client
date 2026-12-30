#pragma once

// The weapon store and the custom loadouts: mp/buyableitems.txt, what the player owns, the names for the menus.
// cg_buyableItems_mp.cpp of the original.

#include <cstdint>

namespace qos
{

enum BuyableItemType : int32_t
{
    BUYABLE_PRIMARY = 0,
    BUYABLE_SECONDARY = 1,
    BUYABLE_GRENADE = 2,
    BUYABLE_GADGET = 3,
    BUYABLE_ATTACHMENT = 4,
    BUYABLE_GOLDEN_PRIMARY = 5,
    BUYABLE_GOLDEN_SECONDARY = 6,
};

struct BuyableItem
{
    BuyableItemType type;
    char name[32];
    int32_t cost;
    char costText[16];
    char indexText[16];
    int32_t unlockIndex;
    uint32_t attachments; // 1 << BuyableAttachment
};

void CG_ParseBuyableItems(); // when its zone is loaded, with the commands; before GamerProfile_Init
int32_t CG_GetBuyableItemCount();
const BuyableItem *CG_GetBuyableItem(int32_t index); // null when there is none
const char *CG_GetBuyableItemName(int32_t index);    // "none" when there is none
bool CG_IsBuyableItemOwned(int32_t index);
int32_t CG_OwnAllBuyableItems(); // unlockall of the Client mod. Returns how many were not owned
void CG_UpdateLoadoutNames(); // the dvars cg_slot1PrimaryWeaponName...

// The lists of the menus: 52 to 63. False: not one of them. jb_mp_s: 0x102DE840, 0x102DDB10
bool CG_GetStoreFeederCount(float feeder, int32_t *count);
bool CG_GetStoreFeederText(float feeder, int32_t index, uint32_t column, const char **text);
// slot name in, "class/default_mp/primary/..." out. jb_mp_s: 0x10293810
void CG_MakeLoadoutResponse(char *text, int32_t size);

} // namespace qos
