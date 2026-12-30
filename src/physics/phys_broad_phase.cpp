#include "phys_broad_phase.h"

#include <utility>

#include "phys_contact_manifold.h"
#include "phys_system.h"

namespace qos
{

broad_phase_memory *g_broad_phase;

constexpr float AABB_PADDING = 0.5099999904632568f;
constexpr float MAX_CLUSTER_SIZE = 170.0f;

static phys_gjk_input make_gjk_input(const broad_phase_info &bpi1, const broad_phase_info &bpi2, phys_gjk_cache_info *cache)
{
    // jb_mp_s: 0x10121610
    phys_gjk_input input;
    input.translation1 = bpi1.m_rb->m_moved_vec;
    input.translation2 = bpi2.m_rb->m_moved_vec;
    input.geom1 = bpi1.m_geom;
    input.geom2 = bpi2.m_geom;
    input.cg_to_world1 = bpi1.m_cg_to_world_xform;
    input.cg_to_world2 = bpi2.m_cg_to_world_xform;
    input.cache = cache;
    return input;
}

// ---- shapes ----

void broad_phase_info::set(rigid_body *rb, const phys_mat44 *rbToWorld, phys_mat44 *cgToWorld, const phys_mat44 *cgToRb,
                           const gjk_base_t *geom, int surfaceType)
{
    m_rb = rb;
    m_rb_to_world_xform = rbToWorld;
    m_cg_to_world_xform = cgToWorld;
    m_cg_to_rb_xform = cgToRb;
    m_geom = geom;
    m_geom_id = geom->m_id;
    m_surface_type = surfaceType;
    m_owner = nullptr;
}

// jb_mp_s: 0x1011D780
void broad_phase_info::prolog()
{
    if (m_flags & BPI_FLAG_CALC_CG_TO_WORLD)
        *m_cg_to_world_xform = phys_full_multiply_mat(*m_rb_to_world_xform, *m_cg_to_rb_xform);
    m_geom->calc_aabb(*m_cg_to_world_xform, &m_aabb_mn, &m_aabb_mx);
    const phys_vec3 &moved = m_rb->m_moved_vec;
    const phys_vec3 padding(AABB_PADDING, AABB_PADDING, AABB_PADDING);
    m_aabb_mn = phys_min(m_aabb_mn, m_aabb_mn + moved) - padding;
    m_aabb_mx = phys_max(m_aabb_mx, m_aabb_mx + moved) + padding;
    if (m_rb->is_dynamic())
        comp_largest_vel();
}

// The speed of the fastest point, to know when the body is at rest.
// jb_mp_s: 0x101B4210
void broad_phase_info::comp_largest_vel() const
{
    constexpr float MIN_SQ = 0.0000010000001f;
    const phys_vec3 &t = m_rb->m_t_vel;
    const phys_vec3 &a = m_rb->m_a_vel;
    float velSq = phys_abs_squared(t);
    const float aSq = phys_abs_squared(a);
    if (aSq >= MIN_SQ)
    {
        phys_vec3 dir = phys_cross(t, a);
        if (phys_abs_squared(dir) < MIN_SQ)
        {
            dir = phys_cross(t + phys_cross(a, {1.0f, 0.0f, 0.0f}), a);
            if (phys_abs_squared(dir) < MIN_SQ)
                dir = phys_cross(t + phys_cross(a, {0.0f, 2.0f, 0.0f}), a);
        }
        if (phys_abs_squared(dir) < MIN_SQ)
            velSq += aSq;
        else
        {
            const phys_vec3 p = phys_full_multiply(*m_cg_to_world_xform, m_geom->support(phys_inv_multiply(*m_cg_to_world_xform, dir)));
            velSq = phys_abs_squared(t + phys_cross(a, p - m_rb->m_mat.w));
        }
    }
    if (velSq > m_rb->m_largest_vel_sq)
        m_rb->m_largest_vel_sq = velSq;
}

// jb_mp_s: 0x1011DE40, without the wheels at its end.
void broad_phase_group::prolog()
{
    for (broad_phase_info *bpi = m_list_bpi_head; bpi; bpi = bpi->next_in_group())
    {
        bpi->prolog();
        m_aabb_mn = bpi == m_list_bpi_head ? bpi->m_aabb_mn : phys_min(m_aabb_mn, bpi->m_aabb_mn);
        m_aabb_mx = bpi == m_list_bpi_head ? bpi->m_aabb_mx : phys_max(m_aabb_mx, bpi->m_aabb_mx);
    }
}

// jb_mp_s: 0x101BC760
void phys_collision_pair::set_contact_point_info_params(contact_point_info &cpi) const
{
    if (m_bpi1->m_owner && m_bpi1->m_owner == m_bpi2->m_owner)
    {
        cpi.m_flags &= ~(uint32_t)contact_point_info::FLAG_10;
        cpi.m_fric_coef = 0.0f;
        cpi.m_bounce_coef = 0.0f;
        cpi.m_max_restitution_vel = 0.0f;
    }
    else
    {
        const surface_type_pair &st = g_broad_phase->surface_types(m_bpi1->m_surface_type, m_bpi2->m_surface_type);
        cpi.m_fric_coef = st.m_fric_coef;
        cpi.m_bounce_coef = st.m_bounce_coef;
        cpi.m_max_restitution_vel = 3400.0f;
        cpi.m_flags = (uint32_t)st.m_priority | (cpi.m_flags & 0xFFFFFFE8);
    }
    cpi.m_flags |= contact_point_info::FLAG_HAS_PCP;
    cpi.m_bpi2 = m_bpi2;
}

// ---- sweep and prune ----

// jb_mp_s: 0x10121FB0
void axis_aligned_sweep_and_prune::init(phys_memory_heap *heap, int maxActivePairs)
{
    m_nodes.init(heap);
    m_gjk_caches.init(heap);
    m_active_pairs.init(heap);
    m_max_active_pairs = maxActivePairs;
    for (int axis = 0; axis < 3; ++axis)
        m_axis_first[axis] = m_axis_last[axis] = nullptr;
    for (sap_active_pair *&list : m_pair_lists)
        list = nullptr;
}

// By their places in the sorted lists.
bool sap_node::overlaps(const sap_node &b) const
{
    for (int axis = 0; axis < 3; ++axis)
    {
        if (m_endpoints[axis][0].m_rank >= b.m_endpoints[axis][1].m_rank || b.m_endpoints[axis][0].m_rank >= m_endpoints[axis][1].m_rank)
            return false;
    }
    return true;
}

// jb_mp_s: 0x101B49E0 and 0x10121D20
bool axis_aligned_sweep_and_prune::add(broad_phase_base *bpb)
{
    sap_node *node = m_nodes.add();
    if (!node)
        return false;
    node->m_bpb = bpb;
    bpb->m_sap_node = node;
    for (int axis = 0; axis < 3; ++axis)
    {
        sap_endpoint &lo = node->m_endpoints[axis][0];
        sap_endpoint &hi = node->m_endpoints[axis][1];
        lo.m_node = node;
        hi.m_node = node;
        hi.m_is_max = true;
        lo.m_next = &hi;
        if (m_axis_last[axis])
            m_axis_last[axis]->m_next = &lo;
        else
            m_axis_first[axis] = &lo;
        m_axis_last[axis] = &hi;
    }
    return true;
}

void axis_aligned_sweep_and_prune::delete_active_pair(sap_active_pair *pair)
{
    m_gjk_caches.remove(pair->m_gjk_cache);
    m_active_pairs.remove(pair);
}

// jb_mp_s: 0x10122950
void axis_aligned_sweep_and_prune::remove(broad_phase_base *bpb)
{
    sap_node *node = bpb->m_sap_node;
    if (!node)
        return;
    bpb->m_sap_node = nullptr;
    for (sap_active_pair *&list : m_pair_lists)
    {
        for (sap_active_pair **link = &list; *link;)
        {
            sap_active_pair *pair = *link;
            if (pair->m_node1 == node || pair->m_node2 == node)
            {
                *link = pair->m_next;
                delete_active_pair(pair);
            }
            else
                link = &pair->m_next;
        }
    }
    // jb_mp_s: 0x10122920
    for (int axis = 0; axis < 3; ++axis)
    {
        sap_endpoint *last = nullptr;
        for (sap_endpoint **link = &m_axis_first[axis]; *link;)
        {
            if ((*link)->m_node == node)
                *link = (*link)->m_next;
            else
            {
                last = *link;
                link = &(*link)->m_next;
            }
        }
        m_axis_last[axis] = last;
    }
    m_nodes.remove(node);
}

// jb_mp_s: 0x10121F30
void axis_aligned_sweep_and_prune::add_active_pair(sap_node *a, sap_node *b)
{
    if (m_active_pairs.m_count >= m_max_active_pairs)
        return;
    sap_active_pair *pair = m_active_pairs.add();
    if (!pair)
        return;
    pair_type type = BPG_BPG;
    if (a->m_bpb->is_bpi())
        type = b->m_bpb->is_bpi() ? BPI_BPI : BPI_BPG;
    else if (b->m_bpb->is_bpi())
    {
        std::swap(a, b);
        type = BPI_BPG;
    }
    pair->m_node1 = a;
    pair->m_node2 = b;
    pair->m_next = m_pair_lists[type];
    m_pair_lists[type] = pair;
}

// jb_mp_s: 0x101B4A20
void axis_aligned_sweep_and_prune::swap(sap_endpoint **a, sap_endpoint **b)
{
    sap_endpoint *down = *b;
    sap_endpoint *up = *a;
    ++up->m_rank;
    --down->m_rank;
    if (up->m_is_max && !down->m_is_max && up->m_node->overlaps(*down->m_node))
    {
        const broad_phase_base &bpb1 = *up->m_node->m_bpb;
        const broad_phase_base &bpb2 = *down->m_node->m_bpb;
        const auto isUserBody = [](const broad_phase_base &bpb) {
            return bpb.is_bpi() && static_cast<const broad_phase_info &>(bpb).m_rb->is_user_rigid_body();
        };
        if (!(isUserBody(bpb1) && isUserBody(bpb2)))
            add_active_pair(up->m_node, down->m_node);
    }
    *a = down;
    *b = up;
}

// jb_mp_s: 0x101B4AC0
void axis_aligned_sweep_and_prune::sort(sap_endpoint **list, int count)
{
    if (count < 3)
    {
        if (count == 2 && list[0]->m_value > list[1]->m_value)
            swap(&list[0], &list[1]);
        return;
    }
    const int half = count / 2;
    sort(list, half);
    sort(list + half, count - half);
    for (int i = half; i < count && list[i - 1]->m_value > list[i]->m_value; ++i)
    {
        for (int j = i; j > 0 && list[j - 1]->m_value > list[j]->m_value; --j)
            swap(&list[j - 1], &list[j]);
    }
}

// jb_mp_s: 0x101226D0
void axis_aligned_sweep_and_prune::do_sap(phys_memory_heap *scratch)
{
    const int count = 2 * m_nodes.m_count;
    if (count)
    {
        for (sap_node *node = m_nodes.m_first; node; node = node->m_next_T_internal)
        {
            for (int axis = 0; axis < 3; ++axis)
            {
                node->m_endpoints[axis][0].m_value = node->m_bpb->m_aabb_mn[axis];
                node->m_endpoints[axis][1].m_value = node->m_bpb->m_aabb_mx[axis];
            }
        }
        uint8_t *mark = scratch->mark();
        sap_endpoint **lists[3];
        for (sap_endpoint **&list : lists)
        {
            list = (sap_endpoint **)scratch->allocate(sizeof(sap_endpoint *) * (size_t)count);
            if (!list)
            {
                scratch->release(mark);
                return;
            }
        }
        for (int axis = 0; axis < 3; ++axis)
        {
            sap_endpoint *e = m_axis_first[axis];
            for (int i = 0; i < count; ++i, e = e->m_next)
            {
                lists[axis][i] = e;
                e->m_rank = i;
            }
        }
        for (sap_endpoint **list : lists)
            sort(list, count);
        for (int axis = 0; axis < 3; ++axis)
        {
            m_axis_first[axis] = lists[axis][0];
            m_axis_last[axis] = lists[axis][count - 1];
            for (int i = 0; i < count; ++i)
                lists[axis][i]->m_next = i + 1 < count ? lists[axis][i + 1] : nullptr;
        }
        scratch->release(mark);
    }
    collect_pairs();
}

// Pairs that are apart are deleted, the others get their shapes compared.
// jb_mp_s: 0x10122000
void axis_aligned_sweep_and_prune::collect_pairs()
{
    for (int type = 0; type < PAIR_TYPE_COUNT; ++type)
    {
        for (sap_active_pair **link = &m_pair_lists[type]; *link;)
        {
            sap_active_pair *pair = *link;
            if (!pair->m_node1->overlaps(*pair->m_node2))
            {
                *link = pair->m_next;
                delete_active_pair(pair);
                continue;
            }
            link = &pair->m_next;
            broad_phase_base *bpb1 = pair->m_node1->m_bpb;
            broad_phase_base *bpb2 = pair->m_node2->m_bpb;
            if (type == BPI_BPI)
            {
                if (!pair->m_gjk_cache)
                    pair->m_gjk_cache = m_gjk_caches.add();
                g_broad_phase->add_pair(static_cast<broad_phase_info *>(bpb1), static_cast<broad_phase_info *>(bpb2), pair->m_gjk_cache);
            }
            else if (type == BPI_BPG)
            {
                broad_phase_info *bpi1 = static_cast<broad_phase_info *>(bpb1);
                for (broad_phase_info *bpi2 = static_cast<broad_phase_group *>(bpb2)->m_list_bpi_head; bpi2; bpi2 = bpi2->next_in_group())
                {
                    if (bpi1->overlaps(*bpi2))
                        g_broad_phase->add_pair(bpi1, bpi2, nullptr);
                }
            }
            else
            {
                for (broad_phase_info *bpi1 = static_cast<broad_phase_group *>(bpb1)->m_list_bpi_head; bpi1; bpi1 = bpi1->next_in_group())
                {
                    if (!bpi1->overlaps(*bpb2))
                        continue;
                    for (broad_phase_info *bpi2 = static_cast<broad_phase_group *>(bpb2)->m_list_bpi_head; bpi2; bpi2 = bpi2->next_in_group())
                    {
                        if (bpi1->overlaps(*bpi2))
                            g_broad_phase->add_pair(bpi1, bpi2, nullptr);
                    }
                }
            }
        }
    }
}

// ---- memory ----

// jb_mp_s: 0x101B41A0 and 0x10121450
void broad_phase_memory::init(phys_memory_heap *heap, const broad_phase_config &config)
{
    m_config = config;
    m_bpis.init(heap);
    m_bpgs.init(heap);
    m_gjk_caches.init(heap);
    m_chosen_pairs.init(heap);
    m_sap.init(heap, config.max_active_pairs);
    m_list_bpb = nullptr;
    m_list_bpb_count = 0;
    m_first_pair = nullptr;
    m_last_pair = nullptr;
    m_gjk_cache_table.clear();
    m_env_bpis.clear();
    m_env_bpgs.clear();
    m_geom_ids.clear();
    m_next_geom_id = 0x20000000;
    for (surface_type_pair &st : m_surface_types)
        st = surface_type_pair();
}

void broad_phase_memory::list_bpb_add(broad_phase_base *bpb)
{
    bpb->m_list_bpb_next = m_list_bpb;
    m_list_bpb = bpb;
    ++m_list_bpb_count;
}

// jb_mp_s: 0x101B3EC0
void broad_phase_memory::list_bpb_remove(broad_phase_base *bpb)
{
    for (broad_phase_base **link = &m_list_bpb; *link; link = &(*link)->m_list_bpb_next)
    {
        if (*link == bpb)
        {
            *link = bpb->m_list_bpb_next;
            bpb->m_list_bpb_next = nullptr;
            --m_list_bpb_count;
            return;
        }
    }
}

// jb_mp_s: 0x10123270
broad_phase_info *broad_phase_memory::create_bpi()
{
    broad_phase_info *bpi = m_bpis.add();
    if (!bpi)
        return nullptr;
    bpi->m_flags = broad_phase_base::FLAG_IS_BPI | broad_phase_base::FLAG_ON_LIST;
    list_bpb_add(bpi);
    return bpi;
}

// jb_mp_s: 0x101232F0
broad_phase_group *broad_phase_memory::create_bpg()
{
    broad_phase_group *bpg = m_bpgs.add();
    if (!bpg)
        return nullptr;
    bpg->m_flags = broad_phase_base::FLAG_IS_BPG;
    list_bpb_add(bpg);
    return bpg;
}

// jb_mp_s: 0x10116220
void broad_phase_memory::group_add(broad_phase_group *bpg, broad_phase_info *bpi)
{
    if (bpi->m_flags & broad_phase_base::FLAG_ON_LIST)
    {
        bpi->m_flags &= ~(uint32_t)broad_phase_base::FLAG_ON_LIST;
        list_bpb_remove(bpi);
    }
    bpi->m_flags |= broad_phase_base::BPI_FLAG_ON_BPG_LIST;
    bpi->m_list_bpb_next = bpg->m_list_bpi_head;
    ++bpg->m_bpi_count;
    bpg->m_list_bpi_head = bpi;
}

// jb_mp_s: 0x101C85A0, 0x101B40B0, 0x101B3F20 and 0x101B3EC0
void broad_phase_memory::destroy(broad_phase_base *bpb)
{
    if (!bpb)
        return;
    m_sap.remove(bpb);
    list_bpb_remove(bpb);
    if (bpb->is_bpi())
    {
        m_bpis.remove(static_cast<broad_phase_info *>(bpb));
        return;
    }
    broad_phase_group *bpg = static_cast<broad_phase_group *>(bpb);
    while (broad_phase_info *bpi = bpg->m_list_bpi_head)
    {
        bpg->m_list_bpi_head = bpi->next_in_group();
        m_bpis.remove(bpi);
    }
    m_bpgs.remove(bpg);
}

// jb_mp_s: 0x1011E180
broad_phase_info *broad_phase_memory::find_env_bpi(const void *key) const
{
    const auto it = m_env_bpis.find(key);
    return it == m_env_bpis.end() ? nullptr : it->second;
}

// jb_mp_s: 0x1011E1B0
broad_phase_group *broad_phase_memory::find_env_bpg(const void *key) const
{
    const auto it = m_env_bpgs.find(key);
    return it == m_env_bpgs.end() ? nullptr : it->second;
}

// jb_mp_s: 0x1011E0A0
broad_phase_info *broad_phase_memory::create_env_bpi(const void *key)
{
    broad_phase_info *bpi = m_transient.allocate<broad_phase_info>();
    if (!bpi)
        return nullptr;
    bpi->m_flags = broad_phase_base::FLAG_STATIC_BPI;
    m_env_bpis[key] = bpi;
    return bpi;
}

// jb_mp_s: 0x1011E0F0
broad_phase_group *broad_phase_memory::create_env_bpg(const void *key, int bpiCount, broad_phase_info **bpis)
{
    broad_phase_group *bpg = m_transient.allocate<broad_phase_group>();
    *bpis = m_transient.allocate<broad_phase_info>(bpiCount);
    if (!bpg || !*bpis)
        return nullptr;
    for (int i = 0; i < bpiCount; ++i)
    {
        (*bpis)[i].m_flags = broad_phase_base::FLAG_IS_BPI;
        group_add(bpg, &(*bpis)[i]);
    }
    bpg->m_flags = broad_phase_base::FLAG_STATIC_BPG;
    m_env_bpgs[key] = bpg;
    return bpg;
}

// jb_mp_s: 0x1011E270
uintptr_t broad_phase_memory::get_geom_id(const void *a, const void *b)
{
    geom_id_info &info = m_geom_ids[{(uintptr_t)a, (uintptr_t)b}];
    if (!info.id)
        info.id = m_next_geom_id++;
    info.used = true;
    return info.id;
}

// jb_mp_s: 0x101212F0 and 0x1011E2E0
void broad_phase_memory::free_unused()
{
    for (phys_gjk_cache_info *cache = m_gjk_caches.m_first; cache;)
    {
        phys_gjk_cache_info *next = cache->m_next_T_internal;
        if (cache->m_flags & phys_gjk_cache_info::FLAG_USED)
            cache->m_flags &= ~(uint32_t)phys_gjk_cache_info::FLAG_USED;
        else
        {
            m_gjk_cache_table.erase(cache->m_key);
            m_gjk_caches.remove(cache);
        }
        cache = next;
    }
    m_next_geom_id = 0x20000000;
    for (auto it = m_geom_ids.begin(); it != m_geom_ids.end();)
    {
        if (!it->second.used)
        {
            it = m_geom_ids.erase(it);
            continue;
        }
        it->second.used = false;
        if (it->second.id > m_next_geom_id)
            m_next_geom_id = it->second.id;
        ++it;
    }
    ++m_next_geom_id;
}

// jb_mp_s: 0x10121240
phys_gjk_cache_info *broad_phase_memory::get_gjk_cache(uintptr_t id1, uintptr_t id2)
{
    const bool swapped = id1 > id2;
    const phys_pair_key key = {swapped ? id2 : id1, swapped ? id1 : id2};
    const auto it = m_gjk_cache_table.find(key);
    if (it != m_gjk_cache_table.end())
    {
        it->second->set_swapped(swapped);
        return it->second;
    }
    if (m_gjk_caches.m_count >= m_config.max_gjk_caches)
        return nullptr;
    phys_gjk_cache_info *cache = m_gjk_caches.add();
    if (!cache)
        return nullptr;
    cache->m_key = key;
    cache->m_flags = swapped ? phys_gjk_cache_info::FLAG_SWAPPED : 0;
    m_gjk_cache_table[key] = cache;
    return cache;
}

// jb_mp_s: 0x10121730
void broad_phase_memory::add_pair(broad_phase_info *bpi1, broad_phase_info *bpi2, phys_gjk_cache_info *cache)
{
    phys_collision_pair *pair = m_transient.allocate<phys_collision_pair>();
    if (!pair)
        return;
    pair->m_bpi1 = bpi1;
    pair->m_bpi2 = bpi2;
    pair->m_gjk_cache = cache;
    if (m_last_pair)
        m_last_pair->m_next = pair;
    else
        m_first_pair = pair;
    m_last_pair = pair;
}

// ---- moving against static ----

struct broad_phase_memory::cluster
{
    phys_vec3 m_aabb_mn;
    phys_vec3 m_aabb_mx;
    broad_phase_base *m_list_bpb = nullptr;
    cluster *m_next = nullptr;
};

// jb_mp_s: 0x101B3FE0
static void sort_along_axis(broad_phase_base **list, int count, int axis)
{
    if (count < 3)
    {
        if (count == 2 && list[0]->m_aabb_mn[axis] > list[1]->m_aabb_mn[axis])
            std::swap(list[0], list[1]);
        return;
    }
    const int half = count / 2;
    sort_along_axis(list, half, axis);
    sort_along_axis(list + half, count - half, axis);
    for (int i = half; i < count && list[i - 1]->m_aabb_mn[axis] > list[i]->m_aabb_mn[axis]; ++i)
    {
        for (int j = i; j > 0 && list[j - 1]->m_aabb_mn[axis] > list[j]->m_aabb_mn[axis]; --j)
            std::swap(list[j - 1], list[j]);
    }
}

// Near objects share a query of the map. first to end is a part of the list, and is sorted.
// jb_mp_s: 0x101B59E0
void broad_phase_memory::do_clusters(broad_phase_base *&first, broad_phase_base *end)
{
    int count = 0;
    phys_vec3 mn(1.0e30f, 1.0e30f, 1.0e30f);
    phys_vec3 mx(-1.0e30f, -1.0e30f, -1.0e30f);
    for (broad_phase_base *bpb = first; bpb != end; bpb = bpb->m_list_bpb_next)
    {
        // jb_mp_s: 0x10122B10
        if (bpb->is_bpi())
            static_cast<broad_phase_info *>(bpb)->prolog();
        else
            static_cast<broad_phase_group *>(bpb)->prolog();
        bpb->m_flags &= ~(uint32_t)broad_phase_base::FLAG_IN_CLUSTER;
        bpb->m_list_bpb_cluster_next = nullptr;
        mn = phys_min(mn, bpb->m_aabb_mn);
        mx = phys_max(mx, bpb->m_aabb_mx);
        ++count;
    }
    if (!count)
        return;
    broad_phase_base **list = (broad_phase_base **)m_transient.allocate(sizeof(broad_phase_base *) * (size_t)count);
    if (!list)
        return;
    int i = 0;
    for (broad_phase_base *bpb = first; bpb != end; bpb = bpb->m_list_bpb_next)
        list[i++] = bpb;

    const phys_vec3 size = mx - mn;
    const int axis = size.x < size.y ? (size.y >= size.z ? 1 : 2) : (size.x < size.z ? 2 : 0);
    sort_along_axis(list, count, axis);
    first = m_list_bpb = list[0];
    for (i = 0; i < count; ++i)
        list[i]->m_list_bpb_next = i + 1 < count ? list[i + 1] : end;

    cluster *firstCluster = nullptr;
    cluster **lastLink = &firstCluster;
    for (int start = 0; start < count; ++start)
    {
        broad_phase_base *bpb = list[start];
        if (bpb->m_flags & broad_phase_base::FLAG_IN_CLUSTER)
            continue;
        bpb->m_flags |= broad_phase_base::FLAG_IN_CLUSTER;
        cluster *c = m_transient.allocate<cluster>();
        if (!c)
            break;
        *lastLink = c;
        lastLink = &c->m_next;
        c->m_aabb_mn = bpb->m_aabb_mn;
        c->m_aabb_mx = bpb->m_aabb_mx;
        c->m_list_bpb = bpb;
        const float axisStart = bpb->m_aabb_mn[axis];
        for (i = start + 1; i < count; ++i)
        {
            broad_phase_base *other = list[i];
            if (other->m_aabb_mn[axis] - axisStart > MAX_CLUSTER_SIZE)
                break;
            if (other->m_flags & broad_phase_base::FLAG_IN_CLUSTER)
                continue;
            const phys_vec3 both_mn = phys_min(c->m_aabb_mn, other->m_aabb_mn);
            const phys_vec3 both_mx = phys_max(c->m_aabb_mx, other->m_aabb_mx);
            const phys_vec3 d = both_mx - both_mn;
            if (!(d.x <= MAX_CLUSTER_SIZE && d.y <= MAX_CLUSTER_SIZE && d.z <= MAX_CLUSTER_SIZE))
                continue;
            c->m_aabb_mn = both_mn;
            c->m_aabb_mx = both_mx;
            other->m_list_bpb_cluster_next = c->m_list_bpb;
            c->m_list_bpb = other;
            other->m_flags |= broad_phase_base::FLAG_IN_CLUSTER;
        }
    }
    for (const cluster *c = firstCluster; c; c = c->m_next)
        do_cluster(*c);
}

// jb_mp_s: 0x10122BF0
void broad_phase_memory::do_cluster(const cluster &c)
{
    const phys_vec3 padding(AABB_PADDING, AABB_PADDING, AABB_PADDING);
    broad_phase_environment env;
    if (m_config.query_environment)
        m_config.query_environment(c.m_aabb_mn - padding, c.m_aabb_mx + padding, env);
    for (broad_phase_base *bpb = c.m_list_bpb; bpb; bpb = bpb->m_list_bpb_cluster_next)
    {
        if (bpb->is_bpi())
            collide_static(*static_cast<broad_phase_info *>(bpb), env);
        else
            collide_static(*static_cast<broad_phase_group *>(bpb), env);
    }
}

// jb_mp_s: 0x101B4D30
bool broad_phase_memory::touches(const broad_phase_info &staticBpi, const broad_phase_info &bpi)
{
    phys_gjk_info gjk;
    return gjk.collide(make_gjk_input(bpi, staticBpi, get_gjk_cache(bpi.m_geom_id, staticBpi.m_geom_id)), COLLISION_GJK_EPS, true);
}

// jb_mp_s: 0x101B56A0
void broad_phase_memory::collide_static(broad_phase_info &bpi, const broad_phase_environment &env)
{
    if (bpi.m_flags & broad_phase_base::BPI_FLAG_NO_STATIC)
        return;
    for (broad_phase_info *s = env.m_list_bpi; s; s = s->m_next_env)
    {
        if (!bpi.overlaps(*s))
            continue;
        if (!(s->m_flags & broad_phase_base::BPI_FLAG_ACTIVATE))
            add_pair(&bpi, s, nullptr);
        else if (!(s->m_flags & broad_phase_base::BPI_FLAG_ACTIVATED) && touches(*s, bpi))
        {
            s->m_flags |= broad_phase_base::BPI_FLAG_ACTIVATED;
            s->m_activate(s->m_activate_userdata);
        }
    }
    for (broad_phase_group *g = env.m_list_bpg; g; g = g->m_next_env)
    {
        if (!bpi.overlaps(*g))
            continue;
        for (broad_phase_info *s = g->m_list_bpi_head; s; s = s->next_in_group())
        {
            if (!(g->m_flags & broad_phase_base::BPG_FLAG_ACTIVATE))
            {
                if (bpi.overlaps(*s))
                    add_pair(&bpi, s, nullptr);
                continue;
            }
            if (g->m_flags & broad_phase_base::BPG_FLAG_ACTIVATED)
                break;
            if (bpi.overlaps(*s) && touches(*s, bpi))
            {
                g->m_flags |= broad_phase_base::BPG_FLAG_ACTIVATED;
                g->m_activate(g->m_activate_userdata);
            }
        }
    }
}

// jb_mp_s: 0x101B4E40, without the wheels.
void broad_phase_memory::collide_static(broad_phase_group &bpg, const broad_phase_environment &env)
{
    if (bpg.m_flags & broad_phase_base::BPG_FLAG_NO_STATIC)
        return;
    if (bpg.m_flags & broad_phase_base::BPG_FLAG_SWEEP)
        sweep_out_of_static(bpg, env);
    for (broad_phase_info *s = env.m_list_bpi; s; s = s->m_next_env)
    {
        if (!bpg.overlaps(*s))
            continue;
        for (broad_phase_info *bpi = bpg.m_list_bpi_head; bpi; bpi = bpi->next_in_group())
        {
            if (!(s->m_flags & broad_phase_base::BPI_FLAG_ACTIVATE))
            {
                if (bpi->overlaps(*s))
                    add_pair(bpi, s, nullptr);
                continue;
            }
            if (s->m_flags & broad_phase_base::BPI_FLAG_ACTIVATED)
                break;
            if (bpi->overlaps(*s) && touches(*s, *bpi))
            {
                s->m_flags |= broad_phase_base::BPI_FLAG_ACTIVATED;
                s->m_activate(s->m_activate_userdata);
            }
        }
    }
    for (broad_phase_group *g = env.m_list_bpg; g; g = g->m_next_env)
    {
        if (!bpg.overlaps(*g))
            continue;
        const bool activate = (g->m_flags & broad_phase_base::BPG_FLAG_ACTIVATE) != 0;
        for (broad_phase_info *bpi = bpg.m_list_bpi_head; bpi; bpi = bpi->next_in_group())
        {
            if (activate && (g->m_flags & broad_phase_base::BPG_FLAG_ACTIVATED))
                break;
            if (!bpi->overlaps(*g))
                continue;
            for (broad_phase_info *s = g->m_list_bpi_head; s; s = s->next_in_group())
            {
                if (activate && (g->m_flags & broad_phase_base::BPG_FLAG_ACTIVATED))
                    break;
                if (!bpi->overlaps(*s))
                    continue;
                if (!activate)
                    add_pair(bpi, s, nullptr);
                else if (touches(*s, *bpi))
                {
                    g->m_flags |= broad_phase_base::BPG_FLAG_ACTIVATED;
                    g->m_activate(g->m_activate_userdata);
                }
            }
        }
    }
}

// Moves each body of a new ragdoll only as far as it can go, with slightly thinner shapes.
// jb_mp_s: 0x101B4BA0
void broad_phase_memory::sweep_out_of_static(broad_phase_group &bpg, const broad_phase_environment &env)
{
    bpg.m_flags &= ~(uint32_t)broad_phase_base::BPG_FLAG_SWEEP;
    phys_gjk_info gjk;
    for (broad_phase_info *bpi = bpg.m_list_bpi_head; bpi; bpi = bpi->next_in_group())
    {
        float lambda = 1.0f;
        gjk_base_t *geom = const_cast<gjk_base_t *>(bpi->m_geom);
        const float radius = geom->get_geom_radius();
        geom->set_geom_radius(radius * 0.899999976f);
        const auto test = [&](const broad_phase_info &s) {
            if (gjk.collide(make_gjk_input(*bpi, s, nullptr), COLLISION_GJK_EPS, false) && lambda > gjk.m_translation_lambda)
                lambda = gjk.m_translation_lambda;
        };
        for (const broad_phase_info *s = env.m_list_bpi; s; s = s->m_next_env)
            test(*s);
        for (const broad_phase_group *g = env.m_list_bpg; g; g = g->m_next_env)
        {
            for (const broad_phase_info *s = g->m_list_bpi_head; s; s = s->next_in_group())
                test(*s);
        }
        geom->set_geom_radius(radius);

        // jb_mp_s: 0x10121070
        rigid_body *rb = bpi->m_rb;
        rb->m_mat.w += rb->m_moved_vec * lambda;
        rb->m_moved_vec *= 1.0f - lambda;
        bpi->prolog();
    }
}

// ---- a step ----

// jb_mp_s: 0x10122D20
void broad_phase_memory::do_chosen_pairs()
{
    for (broad_phase_chosen_pair *pair = m_chosen_pairs.m_first; pair; pair = pair->m_next_T_internal)
    {
        if (pair->m_bpi1->overlaps(*pair->m_bpi2))
            add_pair(pair->m_bpi1, pair->m_bpi2, nullptr);
    }
}

// jb_mp_s: 0x101B5F80
void broad_phase_memory::collide(void *transientBuffer, size_t transientSize)
{
    m_transient.set_buffer(transientBuffer, transientSize);
    m_first_pair = nullptr;
    m_last_pair = nullptr;

    // Things that are pushed get their physics here, and come in front of the list; then those are done too.
    // jb_mp_s: 0x101B5F10
    m_env_bpis.clear();
    m_env_bpgs.clear();
    broad_phase_base *end = nullptr;
    int doneCount = 0;
    while (doneCount != m_list_bpb_count)
    {
        doneCount = m_list_bpb_count;
        broad_phase_base *first = m_list_bpb;
        do_clusters(first, end);
        end = first;
    }

    do_chosen_pairs();
    m_sap.do_sap(&m_transient);

    for (phys_collision_pair *pair = m_first_pair; pair; pair = pair->m_next)
    {
        if (!pair->m_gjk_cache)
            pair->m_gjk_cache = get_gjk_cache(pair->m_bpi1->m_geom_id, pair->m_bpi2->m_geom_id);
    }

    // jb_mp_s: 0x101B0D80 and 0x1012E970
    static phys_contact_manifold_process manifold;
    static phys_gjk_info gjk;
    for (phys_collision_pair *pair = m_first_pair; pair; pair = pair->m_next)
    {
        if (gjk.collide(make_gjk_input(*pair->m_bpi1, *pair->m_bpi2, pair->m_gjk_cache), COLLISION_GJK_EPS, false))
            manifold.process(*pair, gjk);
    }

    m_first_pair = nullptr;
    m_last_pair = nullptr;
    m_env_bpis.clear();
    m_env_bpgs.clear();
}

} // namespace qos
