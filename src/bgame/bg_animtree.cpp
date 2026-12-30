#include "bg_animtree.h"

#include <bgame/bg_public.h>
#include <database/zone/load_menu.h>
#include <database/zone/zone_registry.h>
#include <qcommon/com_base.h>
#include <xanim/xanim.h>

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <ranges>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace qos
{

enum AnimTreeFlags : uint32_t
{
    ANIMTREE_LOOPSYNC = 0x1,
    ANIMTREE_NONLOOPSYNC = 0x2,
    ANIMTREE_COMPLETE = 0x4,
    ANIMTREE_FORCELOAD = 0x8,
    ANIMTREE_ADDITIVE = 0x10,
};

struct AnimTreeNode
{
    std::string name;
    uint32_t flags = 0;
    bool isBlock = false;
    std::vector<AnimTreeNode> children;
};

// What was asked for since the last tree of this user was built.
struct AnimRequest
{
    std::map<std::string, std::vector<uint32_t *>> wanted;
};
static std::map<int32_t, AnimRequest> s_requests; // by anim_user

static std::string ToLower(std::string text)
{
    for (char &letter : text)
        letter = (char)tolower((uint8_t)letter);
    return text;
}

// ---- reading ----

class AnimTreeReader
{
public:
    AnimTreeReader(const char *name, const char *text) : m_name(name), m_at(text) {}

    // A word or one of { } :, and "" at the end. isNewLine: it is the first one of its line.
    std::string Next(bool *isNewLine)
    {
        *isNewLine = false;
        for (;; ++m_at)
        {
            if (*m_at == '\n')
                *isNewLine = true;
            else if (m_at[0] == '/' && m_at[1] == '/')
            {
                while (m_at[1] && m_at[1] != '\n')
                    ++m_at;
            }
            else if (m_at[0] == '/' && m_at[1] == '*')
            {
                const char *end = strstr(m_at + 2, "*/");
                m_at = end ? end + 1 : m_at + strlen(m_at) - 1;
            }
            else if (!*m_at || (uint8_t)*m_at > ' ')
                break;
        }
        const char *start = m_at;
        if (*m_at && strchr("{}:", *m_at))
            ++m_at;
        else
            while ((uint8_t)*m_at > ' ' && !strchr("{}:", *m_at))
                ++m_at;
        return std::string(start, m_at);
    }

    [[noreturn]] void Error(const std::string &text) const
    {
        throw std::runtime_error("animtrees/" + m_name + ".atr: " + text);
    }

private:
    std::string m_name;
    const char *m_at;
};

static uint32_t PropertyFromName(const AnimTreeReader &reader, const std::string &name)
{
    const std::string lower = ToLower(name);
    if (lower == "loopsync") return ANIMTREE_LOOPSYNC;
    if (lower == "nonloopsync") return ANIMTREE_NONLOOPSYNC;
    if (lower == "complete") return ANIMTREE_COMPLETE;
    if (lower == "additive") return ANIMTREE_ADDITIVE;
    if (lower == "forceload") return ANIMTREE_FORCELOAD | ANIMTREE_COMPLETE;
    reader.Error("unknown anim property");
}

// The children of node up to the closing bracket. What nobody asked for is left out. jb_mp_s: AnimTreeParseInternal, see
// scr_animtree.cpp, which does the same for the scripts' own trees.
static void ReadBlock(AnimTreeReader &reader, AnimTreeNode &node, const AnimRequest &request, bool isRoot, bool keepsEmpty, bool isComplete)
{
    std::set<std::string> names;
    bool isNewLine;
    std::string token = reader.Next(&isNewLine);
    while (true)
    {
        if (token.empty())
        {
            if (!isRoot)
                reader.Error("unexpected end of file");
            break;
        }
        if (token == "}")
        {
            if (isRoot)
                reader.Error("bad token");
            break;
        }
        if (token == "{" || token == ":")
            reader.Error("no animation specified for this block");

        AnimTreeNode child;
        child.name = ToLower(token);
        if (!names.insert(child.name).second)
            reader.Error("duplicate animation '" + child.name + "'");
        const bool isWanted = isComplete || request.wanted.count(child.name) != 0;

        token = reader.Next(&isNewLine);
        if (token == ":")
        {
            for (token = reader.Next(&isNewLine); !isNewLine && token != "{" && !token.empty(); token = reader.Next(&isNewLine))
                child.flags |= PropertyFromName(reader, token);
            if (token != "{")
                reader.Error("properties cannot be applied to primitive animations");
        }
        if (token == "{")
        {
            child.isBlock = true;
            const bool completes = isComplete
                || ((child.flags & ANIMTREE_COMPLETE) && ((child.flags & ANIMTREE_FORCELOAD) || isWanted));
            ReadBlock(reader, child, request, false, isWanted, completes);
            if (!child.children.empty())
                node.children.push_back(std::move(child));
            token = reader.Next(&isNewLine);
        }
        else if (isWanted)
            node.children.push_back(std::move(child));
    }
    if (keepsEmpty && node.children.empty())
    {
        AnimTreeNode empty;
        empty.name = node.flags & ANIMTREE_LOOPSYNC ? "void_loop" : "void";
        node.children.push_back(empty);
    }
}

// ---- building ----

static uint32_t CountNodes(const AnimTreeNode &node)
{
    uint32_t count = 1;
    for (const AnimTreeNode &child : node.children)
        count += child.isBlock ? CountNodes(child) : 1;
    return count;
}

static void Connect(AnimRequest &request, const std::string &name, uint32_t index)
{
    const auto found = request.wanted.find(name);
    if (found == request.wanted.end())
        return;
    for (uint32_t *animIndex : found->second)
        *animIndex = index;
    request.wanted.erase(found);
}

// jb_mp_s: 0x1022EE10. The children of a node lie together; additive ones come last. The DLL walks through them from the
// last in the file to the first, because that is how its script arrays are linked. The numbers of the animations are sent
// (legsAnim, torsoAnim), so a client or server of the original only plays the right ones when the order is the same.
static uint32_t CreateNodes(XAnim_s *anims, AnimRequest &request, const AnimTreeNode &node, uint32_t index, uint32_t childIndex)
{
    XAnimBlend(anims, index, node.name.c_str(), childIndex, (uint32_t)node.children.size(), node.flags);
    uint32_t animIndex = childIndex;
    childIndex += (uint32_t)node.children.size();
    for (int32_t additive = 0; additive < 2; ++additive)
    {
        for (const AnimTreeNode &child : std::views::reverse(node.children))
        {
            if ((child.isBlock && (child.flags & ANIMTREE_ADDITIVE) != 0) != (additive != 0))
                continue;
            if (child.isBlock)
                childIndex = CreateNodes(anims, request, child, animIndex, childIndex);
            else
                XAnimCreate(anims, animIndex, child.name.c_str());
            Connect(request, child.name, animIndex);
            ++animIndex;
        }
    }
    return childIndex;
}

static void FindAnim(const char *, const char *name, uint32_t *animIndex, int32_t animUser)
{
    s_requests[animUser].wanted[ToLower(name)].push_back(animIndex);
}

static XAnim_s *LoadTree(const char *tree, int32_t animUser, uint32_t *animCount)
{
    AnimRequest request = std::move(s_requests[animUser]);
    s_requests.erase(animUser);
    const std::string fileName = std::string("animtrees/") + tree + ".atr";
    const RawFile *file = (const RawFile *)DB_FindXAssetHeader(ASSET_TYPE_RAWFILE, fileName.c_str(), false);
    if (!file || !file->buffer)
        throw std::runtime_error("unknown anim tree '" + std::string(tree) + "'");

    AnimTreeReader reader(tree, file->buffer);
    AnimTreeNode root;
    root.name = "root";
    root.isBlock = true;
    ReadBlock(reader, root, request, true, true, false);
    *animCount = CountNodes(root);
    XAnim_s *anims = XAnimCreateAnims(tree, *animCount, [](size_t size) { return calloc(1, size); });
    Connect(request, "root", 0);
    if (CreateNodes(anims, request, root, 0, 1) != *animCount)
        reader.Error("the size of the tree is wrong");
    XAnimSetupSyncNodes(anims);
    if (!request.wanted.empty())
        reader.Error("animation '" + request.wanted.begin()->first + "' not defined in anim tree");
    return anims;
}

void BG_ConnectPlayerAnims()
{
    BGAnimHooks hooks;
    hooks.findAnim = FindAnim;
    hooks.loadTree = LoadTree;
    hooks.getAnimInfo = BG_GetXAnimInfo;
    BG_SetAnimHooks(hooks);
}

} // namespace qos
