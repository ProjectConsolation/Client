#include "cg_buyable_items.h"

#include <database/db_connect.h>
#include <qcommon/com_base.h>
#include <qcommon/live_storage.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace qos
{

constexpr int32_t MAX_BUYABLE_ITEMS = 128;
constexpr int32_t OWNED_ITEM_BITS = 128;
constexpr int32_t NO_ITEM = -1;

struct BuyableAttachment
{
    const char *name;    // 0x10559C94
    const char *text;    // 0x1148F7D8, 145 bytes for each
    const char *suffix;  // 0x1148F829: of the weapon with it
    const char *number;  // 0x1148F818
    int32_t needs[2];    // the attachments in the order of the item list that must be owned
};
// jb_mp_s: 0x102AD670, 0x102AD9A0
static constexpr BuyableAttachment s_attachments[] = {
    { "none", "@MPUI_NO_ATTACHMENT", "", "0", { NO_ITEM, NO_ITEM } },
    { "silencer", "@MPUI_SILENCER", "_silencer", "1", { 0, NO_ITEM } },
    { "scope", "@MPUI_SCOPE", "_scope", "2", { 1, NO_ITEM } },
    { "red_dot", "@MPUI_RED_DOT", "_red_dot", "3", { 2, NO_ITEM } },
    { "acog", "@MPUI_ACOG", "_acog", "4", { 3, NO_ITEM } },
    { "silencer_scope", "@MPUI_SILENCER_SCOPE", "_silencer_scope", "5", { 0, 1 } },
    { "silencer_red_dot", "@MPUI_SILENCER_RED_DOT", "_silencer_red_dot", "6", { 0, 2 } },
    { "silencer_acog", "@MPUI_SILENCER_ACOG", "_silencer_acog", "7", { 0, 3 } },
};
constexpr int32_t ATTACHMENT_COUNT = (int32_t)std::size(s_attachments);

static std::vector<BuyableItem> s_items;               // 0x12A87150, count 0x11A76538
static bool s_isAttachmentShown[ATTACHMENT_COUNT];     // 0x1148F828

static int32_t DvarInt(const char *name)
{
    return (int32_t)base::Dvar_Number(name);
}

// ---- the list ----

int32_t CG_GetBuyableItemCount()
{
    return (int32_t)s_items.size();
}

const BuyableItem *CG_GetBuyableItem(int32_t index)
{
    return index >= 0 && index < CG_GetBuyableItemCount() ? &s_items[(size_t)index] : nullptr;
}

const char *CG_GetBuyableItemName(int32_t index)
{
    const BuyableItem *const item = CG_GetBuyableItem(index);
    return item ? item->name : "none";
}

// jb_mp_s: 0x102AD8B0
bool CG_IsBuyableItemOwned(int32_t index)
{
    const BuyableItem *const item = CG_GetBuyableItem(index);
    return item && item->unlockIndex >= 0 && item->unlockIndex < OWNED_ITEM_BITS
        && GamerProfile_GetOwnedItems()[item->unlockIndex >> 5] & 1u << (item->unlockIndex & 31);
}

static void AddOwnedItem(const BuyableItem &item)
{
    if (item.unlockIndex < 0 || item.unlockIndex >= OWNED_ITEM_BITS)
        return;
    uint32_t &bits = GamerProfile_GetOwnedItems()[item.unlockIndex >> 5];
    const uint32_t bit = 1u << (item.unlockIndex & 31);
    if (bits & bit)
        return;
    bits |= bit;
    GamerProfile_MarkChanged();
}

int32_t CG_OwnAllBuyableItems()
{
    int32_t count = 0;
    for (int32_t i = 0; i < CG_GetBuyableItemCount(); ++i)
    {
        count += !CG_IsBuyableItemOwned(i);
        AddOwnedItem(s_items[(size_t)i]);
    }
    return count;
}

// A word, or one of { }. "" at the end.
static std::string NextWord(const char **text)
{
    const char *at = *text;
    while (true)
    {
        while (*at && (uint8_t)*at <= ' ')
            ++at;
        if (at[0] != '/' || at[1] != '/')
            break;
        while (*at && *at != '\n')
            ++at;
    }
    const char *const start = at;
    if (*at == '{' || *at == '}')
        ++at;
    else
        while ((uint8_t)*at > ' ' && *at != '{' && *at != '}')
            ++at;
    *text = at;
    return std::string(start, at);
}

static BuyableItemType GetItemType(const std::string &word)
{
    static constexpr struct
    {
        const char *name;
        BuyableItemType type;
    } types[] = {
        { "Primary_Weapon", BUYABLE_PRIMARY },
        { "Secondary_Weapon", BUYABLE_SECONDARY },
        { "Grenade", BUYABLE_GRENADE },
        { "Gadget", BUYABLE_GADGET },
        { "Golden_Primary", BUYABLE_GOLDEN_PRIMARY },
        { "Golden_Secondary", BUYABLE_GOLDEN_SECONDARY },
    };
    for (const auto &entry : types)
        if (!_stricmp(entry.name, word.c_str()))
            return entry.type;
    return BUYABLE_ATTACHMENT;
}

static BuyableItem ParseItem(const char **text, int32_t index)
{
    BuyableItem item{};
    snprintf(item.indexText, sizeof(item.indexText), "%d", index);
    const auto isKey = [](const std::string &word, const char *key) { return !_stricmp(word.c_str(), key); };
    for (std::string word = NextWord(text); !word.empty() && word != "}"; word = NextWord(text))
    {
        if (isKey(word, "type"))
            item.type = GetItemType(NextWord(text));
        else if (isKey(word, "name"))
            snprintf(item.name, sizeof(item.name), "%s", NextWord(text).c_str());
        else if (isKey(word, "cost"))
        {
            item.cost = atoi(NextWord(text).c_str());
            snprintf(item.costText, sizeof(item.costText), "%d", item.cost);
        }
        else if (isKey(word, "unlockindex"))
        {
            item.unlockIndex = atoi(NextWord(text).c_str());
            if (!item.cost) // what costs nothing is owned; the cost has to come first
                AddOwnedItem(item);
        }
        else if (isKey(word, "attachments"))
        {
            NextWord(text); // {
            for (std::string name = NextWord(text); !name.empty() && name != "}"; name = NextWord(text))
                for (int32_t i = 1; i < ATTACHMENT_COUNT; ++i)
                    if (isKey(name, s_attachments[i].name))
                        item.attachments |= 1u << i;
        }
    }
    return item;
}

// ---- loadouts ----

// jb_mp_s: 0x10242900
void CG_UpdateLoadoutNames()
{
    static constexpr const char *itemParts[] = { "PrimaryWeapon", "SecondaryWeapon", "Grenade", "Gadget1", "Gadget2" };
    static constexpr const char *attachmentParts[] = { "PrimaryAttachment", "SecondaryAttachment" };
    for (int32_t slot = 1; slot <= LOADOUT_SLOT_COUNT; ++slot)
    {
        const std::string prefix = "cg_slot" + std::to_string(slot);
        for (const char *part : itemParts)
            base::Dvar_SetText((prefix + part + "Name").c_str(), CG_GetBuyableItemName(DvarInt((prefix + part).c_str())));
        for (const char *part : attachmentParts)
        {
            const int32_t attachment = DvarInt((prefix + part).c_str());
            base::Dvar_SetText((prefix + part + "Name").c_str(),
                s_attachments[attachment > 0 && attachment < ATTACHMENT_COUNT ? attachment : 0].name);
        }
    }
}

// jb_mp_s: 0x102ADEF0
static void ResetLoadouts_f()
{
    for (int32_t slot = 1; slot <= LOADOUT_SLOT_COUNT; ++slot)
    {
        for (const char *part : { "PrimaryWeapon", "SecondaryWeapon", "Grenade", "Gadget1", "Gadget2", "PrimaryAttachment",
                 "SecondaryAttachment" })
        {
            const std::string name = "cg_slot" + std::to_string(slot) + part;
            base::Dvar_SetText(name.c_str(), base::Dvar_DefaultText(name.c_str()).c_str());
        }
    }
    CG_UpdateLoadoutNames();
}

void CG_MakeLoadoutResponse(char *text, int32_t size)
{
    const std::string prefix = std::string("cg_slot") + text;
    const auto itemName = [&](const char *part) {
        const int32_t index = DvarInt((prefix + part).c_str());
        return std::string(index == NO_ITEM ? "NONE" : CG_GetBuyableItemName(index));
    };
    const auto weaponName = [&](const char *part, const char *attachmentPart) {
        const uint32_t attachment = (uint32_t)DvarInt((prefix + attachmentPart).c_str());
        const std::string name = itemName(part);
        return name == "NONE" || attachment >= (uint32_t)ATTACHMENT_COUNT ? name : name + s_attachments[attachment].suffix;
    };
    std::string response = "class/default_mp";
    response += "/primary/" + weaponName("PrimaryWeapon", "PrimaryAttachment");
    response += "/sidearm/" + weaponName("SecondaryWeapon", "SecondaryAttachment");
    const std::string grenade = itemName("Grenade");
    response += "/gren/" + (grenade == "NONE" ? grenade : grenade + "=1");
    response += "/gadget1/" + itemName("Gadget1");
    response += "/gadget2/" + itemName("Gadget2");
    response += "/skin/SKIN_GENERIC_ONE";
    snprintf(text, (size_t)size, "%s", response.c_str());
}

// ---- the store ----

// jb_mp_s: 0x102AE910
static void UpdateBalance()
{
    int32_t spent = 0;
    for (int32_t i = 0; i < CG_GetBuyableItemCount(); ++i)
        if (CG_IsBuyableItemOwned(i))
            spent += s_items[(size_t)i].cost;
    base::Dvar_SetText("cg_buyable_items_balance", std::to_string(DvarInt("cg_buyable_items_total_money") - spent).c_str());
}

// jb_mp_s: 0x102AE9C0
static void UpdateAvailableMoney_f()
{
    base::Dvar_SetText("cg_buyable_items_total_money", std::to_string(LiveStorage_GetStatByName("MONEY")).c_str());
    UpdateBalance();
}

// A golden gun is there for those who have the gun itself. jb_mp_s: 0x102ADC50
static bool CanBeBought(const BuyableItem &item)
{
    constexpr const char *PREFIX = "gold_";
    if (item.type != BUYABLE_GOLDEN_PRIMARY && item.type != BUYABLE_GOLDEN_SECONDARY)
        return true;
    if (_strnicmp(item.name, PREFIX, strlen(PREFIX)))
    {
        base::PrintError(14, "Expected the golden gun item '%s' to have the prefix 'gold_' and it does not.", item.name);
        return false;
    }
    const BuyableItemType type = item.type == BUYABLE_GOLDEN_SECONDARY ? BUYABLE_SECONDARY : BUYABLE_PRIMARY;
    for (int32_t i = 0; i < CG_GetBuyableItemCount(); ++i)
        if (s_items[(size_t)i].type == type && !_stricmp(s_items[(size_t)i].name, item.name + strlen(PREFIX)))
            return CG_IsBuyableItemOwned(i);
    return false;
}

// The index of the n-th item of a type, or NO_ITEM
static int32_t FindItemOfType(int32_t type, int32_t number)
{
    for (int32_t i = 0; i < CG_GetBuyableItemCount(); ++i)
        if (s_items[(size_t)i].type == type && !number--)
            return i;
    return NO_ITEM;
}

// jb_mp_s: 0x102AEA30. The DLL also gives achievements of XLive for complete collections (0x102ADD10).
static void BuySelectedItem_f()
{
    if (s_items.empty())
        return;
    const int32_t found = FindItemOfType(DvarInt("cg_weapon_store_current_category"), DvarInt("cg_currentlySelectedBuyableItem"));
    // The DLL takes the last item of the list when there is no such one.
    const BuyableItem &item = found == NO_ITEM ? s_items.back() : s_items[(size_t)found];
    if (!CanBeBought(item))
        return;
    if (DvarInt("cg_buyable_items_balance") >= item.cost)
        AddOwnedItem(item);
    UpdateBalance();
}

// jb_mp_s: 0x102AD980
static void ResetPurchasedItems_f()
{
    memset(GamerProfile_GetOwnedItems(), 0, OWNED_ITEM_BITS / 8);
    GamerProfile_MarkChanged();
}

// Which attachments the weapon of the attachment menu can have. Returns their number. jb_mp_s: 0x102AD9A0
static int32_t UpdateShownAttachments()
{
    const BuyableItem *const weapon = CG_GetBuyableItem(DvarInt("cg_current_attachment_screen_weapon"));
    const int32_t firstAttachment = std::max(FindItemOfType(BUYABLE_ATTACHMENT, 0), 0);
    int32_t count = 0;
    for (int32_t i = 0; i < ATTACHMENT_COUNT; ++i)
    {
        bool isShown = !i || (weapon && weapon->attachments & 1u << i);
        for (const int32_t need : s_attachments[i].needs)
            isShown = isShown && (need == NO_ITEM || CG_IsBuyableItemOwned(firstAttachment + need));
        s_isAttachmentShown[i] = isShown;
        count += isShown;
    }
    return count;
}

// ---- the lists of the menus ----

enum StoreFeeder : int32_t
{
    FEEDER_FIRST_OWNED = 52, // primary, secondary, grenades, gadgets: what is owned, golden guns with their kind
    FEEDER_FIRST_TYPE = 56,  // all of a BuyableItemType
    FEEDER_LAST_TYPE = 62,
    FEEDER_ATTACHMENTS = 63,
};

// jb_mp_s: 0x102AD610
static bool IsOfCategory(const BuyableItem &item, int32_t category)
{
    return item.type == category || (category == BUYABLE_PRIMARY && item.type == BUYABLE_GOLDEN_PRIMARY)
        || (category == BUYABLE_SECONDARY && item.type == BUYABLE_GOLDEN_SECONDARY);
}

static int32_t FindOwnedItem(int32_t category, int32_t number)
{
    for (int32_t i = 0; i < CG_GetBuyableItemCount(); ++i)
        if (IsOfCategory(s_items[(size_t)i], category) && CG_IsBuyableItemOwned(i) && !number--)
            return i;
    return NO_ITEM;
}

bool CG_GetStoreFeederCount(float feeder, int32_t *count)
{
    const int32_t number = (int32_t)feeder;
    if ((float)number != feeder || number < FEEDER_FIRST_OWNED || number > FEEDER_ATTACHMENTS)
        return false;
    *count = 0;
    if (number == FEEDER_ATTACHMENTS)
        *count = UpdateShownAttachments();
    else if (number >= FEEDER_FIRST_TYPE)
        while (FindItemOfType(number - FEEDER_FIRST_TYPE, *count) != NO_ITEM)
            ++*count;
    else
        while (FindOwnedItem(number - FEEDER_FIRST_OWNED, *count) != NO_ITEM)
            ++*count;
    return true;
}

static std::string UpperCase(std::string text)
{
    for (char &letter : text)
        letter = (char)toupper((uint8_t)letter);
    return text;
}

bool CG_GetStoreFeederText(float feeder, int32_t index, uint32_t column, const char **text)
{
    static std::string s_text; // 0x12B3F178
    const int32_t number = (int32_t)feeder;
    if ((float)number != feeder || number < FEEDER_FIRST_OWNED || number > FEEDER_ATTACHMENTS)
        return false;
    *text = "";
    if (number == FEEDER_ATTACHMENTS)
    {
        for (const BuyableAttachment &attachment : s_attachments)
        {
            if (!s_isAttachmentShown[&attachment - s_attachments] || index--)
                continue;
            const char *const columns[] = { attachment.text, attachment.number, attachment.name };
            *text = column < std::size(columns) ? columns[column] : "";
            return true;
        }
        return true;
    }
    const bool isStore = number >= FEEDER_FIRST_TYPE;
    const int32_t found = isStore ? FindItemOfType(number - FEEDER_FIRST_TYPE, index) : FindOwnedItem(number - FEEDER_FIRST_OWNED, index);
    if (found == NO_ITEM)
    {
        if (isStore)
            *text = "ERROR IN BUYABLE ITEMS";
        return true;
    }
    const BuyableItem &item = s_items[(size_t)found];
    if (!column)
    {
        s_text = UpperCase(std::string("@MPUI_") + item.name);
        *text = s_text.c_str();
    }
    else if (isStore && column == 1)
        *text = item.costText;
    else if (isStore && column == 2)
        *text = !CanBeBought(item) ? "locked" : CG_IsBuyableItemOwned(found) ? "purchased" : "not_purchased";
    else if (isStore && column == 3)
    {
        s_text = UpperCase(std::string("icon_") + item.name);
        *text = s_text.c_str();
    }
    else if (!isStore && column == 1)
        *text = item.indexText;
    else if (!isStore && column == 2)
        *text = item.name;
    return true;
}

// ---- start ----

// jb_mp_s: 0x102AEB20
void CG_ParseBuyableItems()
{
    if (!s_items.empty())
        return;
    base::Command_Add("cg_BuySelectedItem", BuySelectedItem_f);
    base::Command_Add("cg_customLoadoutReset", ResetLoadouts_f);
    base::Command_Add("cg_resetPurchasedItems", ResetPurchasedItems_f);
    // The DLL sets the names of the slot in cg_currentEditSlot only (0x102BDE70); those of the others do not change.
    base::Command_Add("cg_updateCustomLoadoutDvars", CG_UpdateLoadoutNames);
    base::Command_Add("cg_updateAvailableMoney", UpdateAvailableMoney_f);
    const char *text = DB_ReadRawFile("mp/buyableitems.txt");
    if (!text)
        throw std::runtime_error("Could not load the file 'mp/buyableitems.txt'");
    for (std::string word = NextWord(&text); !word.empty(); word = NextWord(&text))
    {
        if (_stricmp(word.c_str(), "BuyableItem"))
            continue;
        if (CG_GetBuyableItemCount() >= MAX_BUYABLE_ITEMS)
            throw std::runtime_error("Too many items in 'mp/buyableitems.txt'");
        NextWord(&text); // {
        s_items.push_back(ParseItem(&text, CG_GetBuyableItemCount()));
    }
    CG_UpdateLoadoutNames();
}

} // namespace qos
