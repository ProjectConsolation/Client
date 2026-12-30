#include "phys_system.h"

#include <type_traits>
#include <utility>

namespace qos
{

physics_system *g_physics_system;

// jb_mp_s: 0x101BE3A0, 0x101B36F0 and 0x101B34F0
bool physics_system::init(phys_memory_heap *heap, const physics_system_config &config)
{
    m_rigid_bodies.init(heap);
    m_user_rigid_bodies.init(heap);
    m_points.init(heap);
    m_hinges.init(heap);
    m_distances.init(heap);
    m_ragdolls.init(heap);
    m_angular_actuators.init(heap);
    m_contacts.init(heap);
    m_contact_table.clear();
    m_environment_rigid_body.set_environment();
    m_tick = 0;
    m_contact_heap = 0;
    m_in_collision = false;
    g_physics_system = this;
    g_broad_phase = &m_broad_phase;
    g_phys_geom_pools.init(heap);
    m_broad_phase.init(heap, config.broad_phase);

    for (phys_memory_heap &contactHeap : m_contact_heaps)
    {
        void *buffer = heap->allocate(config.contact_memory);
        contactHeap.set_buffer(buffer, buffer ? config.contact_memory : 0);
        if (!buffer)
            return false;
    }
    m_scratch_buffer = heap->allocate(config.scratch_memory);
    m_scratch_size = m_scratch_buffer ? config.scratch_memory : 0;
    return m_scratch_buffer != nullptr;
}

// ---- contacts ----

// jb_mp_s: 0x1012F900
contact_point_info *physics_system::create_contact_point_info(int pointCount)
{
    phys_memory_heap &heap = m_contact_heaps[m_contact_heap];
    uint8_t *mark = heap.mark();
    contact_point_info *cpi = heap.allocate<contact_point_info>();
    phys_vec3 *b1_r_loc = heap.allocate<phys_vec3>(pointCount);
    phys_vec3 *b2_r_loc = heap.allocate<phys_vec3>(pointCount);
    pulse_sum_cache *caches = heap.allocate<pulse_sum_cache>(4 * pointCount);
    if (!cpi || !b1_r_loc || !b2_r_loc || !caches)
    {
        heap.release(mark);
        return nullptr;
    }
    cpi->m_point_count = pointCount;
    cpi->m_list_b1_r_loc = b1_r_loc;
    cpi->m_list_b2_r_loc = b2_r_loc;
    cpi->m_list_pulse_sum_cache = caches;
    return cpi;
}

// jb_mp_s: 0x1011FB50
rigid_body_constraint_contact *physics_system::find_or_create_contact(rigid_body *b1, rigid_body *b2)
{
    phys_pair_key key = {(uintptr_t)b1, (uintptr_t)b2};
    if (key.a >= key.b)
        std::swap(key.a, key.b);
    const auto it = m_contact_table.find(key);
    if (it != m_contact_table.end())
        return it->second;
    rigid_body_constraint_contact *rbc = create_constraint(m_contacts, b1, b2);
    if (rbc)
    {
        rbc->m_key = key;
        m_contact_table[key] = rbc;
    }
    return rbc;
}

void physics_system::destroy_contact(rigid_body_constraint_contact *rbc)
{
    m_contact_table.erase(rbc->m_key);
    m_contacts.remove(rbc);
}

static int count_points(const contact_point_info *cpi)
{
    int count = 0;
    for (; cpi; cpi = cpi->m_next_link)
        count += cpi->m_point_count;
    return count;
}

// Part of 0x101B37D0.
void physics_system::delete_old_contacts()
{
    for (rigid_body_constraint_contact *rbc = m_contacts.m_first; rbc;)
    {
        rigid_body_constraint_contact *next = rbc->m_next_T_internal;
        if (!count_points(rbc->m_list_contact_point_info))
            destroy_contact(rbc);
        rbc = next;
    }
}

// Merge sort of the DLL: before(a, b) when a must come before b.
template <typename T, typename Before>
static void phys_sort(T **list, int count, Before before)
{
    if (count < 3)
    {
        if (count == 2 && before(list[1], list[0]))
            std::swap(list[0], list[1]);
        return;
    }
    const int half = count / 2;
    phys_sort(list, half, before);
    phys_sort(list + half, count - half, before);
    for (int i = half; i < count && before(list[i], list[i - 1]); ++i)
    {
        for (int j = i; j > 0 && before(list[j], list[j - 1]); --j)
            std::swap(list[j - 1], list[j]);
    }
}

// Those with the map come first, so contacts between objects have the last word.
// jb_mp_s: 0x10123A00 and 0x101B2B90
void physics_system::sort_contacts(phys_memory_heap *scratch)
{
    const int count = m_contacts.m_count;
    if (count < 4)
        return;
    rigid_body_constraint_contact **list =
        (rigid_body_constraint_contact **)scratch->allocate(sizeof(rigid_body_constraint_contact *) * (size_t)count);
    if (!list)
        return;
    int i = 0;
    for (rigid_body_constraint_contact *rbc = m_contacts.m_first; rbc; rbc = rbc->m_next_T_internal)
        list[i++] = rbc;
    phys_sort(list, count, [](const rigid_body_constraint_contact *a, const rigid_body_constraint_contact *b) {
        return a->m_solver_priority < b->m_solver_priority;
    });
    m_contacts.m_first = list[0];
    for (i = 0; i < count; ++i)
    {
        list[i]->m_prev_T_internal = i ? list[i - 1] : nullptr;
        list[i]->m_next_T_internal = i + 1 < count ? list[i + 1] : nullptr;
    }
}

// ---- partitions ----

// jb_mp_s: 0x101B27F0
static void merge_partition(rigid_body *into, rigid_body *from)
{
    rb_inplace_partition_node &a = into->m_partition_node;
    rb_inplace_partition_node &b = from->m_partition_node;
    a.m_partition_tail->m_partition_node.m_next_node = from;
    a.m_partition_tail = b.m_partition_tail;
    a.m_partition_size += b.m_partition_size;
    for (rigid_body *rb = from; rb; rb = rb->m_partition_node.m_next_node)
        rb->m_partition_node.m_partition_head = into;
    b.m_partition_tail = nullptr;
    b.m_partition_size = 0;
}

static void count_contacts(const rigid_body_constraint_contact &rbc)
{
    const int now = count_points(rbc.m_list_contact_point_info);
    const int last = count_points(rbc.m_list_contact_point_info_last);
    const int count = last <= now ? now : last;
    rbc.b1->m_contact_count += count;
    rbc.b2->m_contact_count += count;
}

template <typename C>
void physics_system::join_partitions(C *first)
{
    for (C *c = first; c; c = c->m_next_T_internal)
    {
        if constexpr (!std::is_same_v<C, rigid_body_constraint_contact>)
        {
            ++c->b1->m_constraint_count;
            ++c->b2->m_constraint_count;
        }
        else
            count_contacts(*c);
        rigid_body *a = c->b1->m_partition_node.m_partition_head;
        rigid_body *b = c->b2->m_partition_node.m_partition_head;
        if (!a || !b || a == b)
            continue;
        if (a->m_partition_node.m_partition_size < b->m_partition_node.m_partition_size)
            merge_partition(b, a);
        else
            merge_partition(a, b);
    }
}

template <typename C, C *rb_inplace_partition_node::*LIST>
void physics_system::distribute(C *first)
{
    for (C *c = first; c; c = c->m_next_T_internal)
    {
        rigid_body *head = c->b1->m_partition_node.m_partition_head;
        if (!head)
            head = c->b2->m_partition_node.m_partition_head;
        if (!head)
            continue; // SUQOS: DEVIATION - nothing to solve; the DLL would write to null
        c->m_next = head->m_partition_node.*LIST;
        head->m_partition_node.*LIST = c;
    }
}

// How often a partition must be solved for its most impatient body.
// jb_mp_s: 0x10123970
static int comp_partition_steps(rigid_body *partition, float deltaT)
{
    partition->m_partition_delta_t = deltaT;
    float maxDeltaT = partition->m_max_delta_t;
    for (const rigid_body *rb = partition->m_partition_node.m_next_node; rb; rb = rb->m_partition_node.m_next_node)
    {
        if (maxDeltaT > rb->m_max_delta_t)
            maxDeltaT = rb->m_max_delta_t;
    }
    int steps = (int)(deltaT / maxDeltaT);
    if (!steps)
        steps = 1;
    if (deltaT / (float)steps > maxDeltaT)
        ++steps;
    partition->m_partition_num_steps = steps;
    return steps;
}

// Groups the bodies that constraints join. The smallest group is the first of the list.
// jb_mp_s: 0x101B2C40
rigid_body *physics_system::make_partitions(phys_memory_heap *scratch, float deltaT, int *maxSteps)
{
    const auto reset = [](rigid_body &rb) {
        rb.m_constraint_count = 0;
        rb.m_contact_count = 0;
        rb.m_partition_node = rb_inplace_partition_node();
    };
    reset(m_environment_rigid_body);
    for (user_rigid_body *rb = m_user_rigid_bodies.m_first; rb; rb = rb->m_next_T_internal)
        reset(*rb);
    for (rigid_body *rb = m_rigid_bodies.m_first; rb; rb = rb->m_next_T_internal)
    {
        reset(*rb);
        rb->m_partition_node.m_partition_head = rb;
        rb->m_partition_node.m_partition_tail = rb;
        rb->m_partition_node.m_partition_size = 1;
    }

    join_partitions(m_points.m_first);
    join_partitions(m_hinges.m_first);
    join_partitions(m_distances.m_first);
    join_partitions(m_ragdolls.m_first);
    join_partitions(m_angular_actuators.m_first);
    join_partitions(m_contacts.m_first);

    distribute<rigid_body_constraint_point, &rb_inplace_partition_node::m_rbc_point_first>(m_points.m_first);
    distribute<rigid_body_constraint_hinge, &rb_inplace_partition_node::m_rbc_hinge_first>(m_hinges.m_first);
    distribute<rigid_body_constraint_distance, &rb_inplace_partition_node::m_rbc_dist_first>(m_distances.m_first);
    distribute<rigid_body_constraint_ragdoll, &rb_inplace_partition_node::m_rbc_ragdoll_first>(m_ragdolls.m_first);
    distribute<rigid_body_constraint_angular_actuator, &rb_inplace_partition_node::m_rbc_angular_actuator_first>(m_angular_actuators.m_first);
    distribute<rigid_body_constraint_contact, &rb_inplace_partition_node::m_rbc_contact_first>(m_contacts.m_first);

    *maxSteps = 0;
    rigid_body **list = (rigid_body **)scratch->allocate(sizeof(rigid_body *) * (size_t)(m_rigid_bodies.m_count + 1));
    if (!list)
        return nullptr;
    int count = 0;
    for (rigid_body *rb = m_rigid_bodies.m_first; rb; rb = rb->m_next_T_internal)
    {
        if (rb->m_partition_node.m_partition_size <= 0)
            continue;
        const int steps = comp_partition_steps(rb, deltaT);
        if (steps > *maxSteps)
            *maxSteps = steps;
        list[count++] = rb;
    }
    // jb_mp_s: 0x101B2AD0
    phys_sort(list, count, [](const rigid_body *a, const rigid_body *b) {
        return a->m_partition_node.m_partition_size > b->m_partition_node.m_partition_size;
    });
    rigid_body *first = nullptr;
    for (int i = 0; i < count; ++i)
    {
        list[i]->m_next_partition = first;
        first = list[i];
    }
    return first;
}

// ---- a frame ----

// jb_mp_s: 0x101B37D0
void physics_system::step(float deltaT, bool last)
{
    m_delta_t = deltaT;
    for (user_rigid_body *rb = m_user_rigid_bodies.m_first; rb; rb = rb->m_next_T_internal)
        rb->m_flags |= rigid_body::FLAG_COLLISION_PROLOG;
    for (rigid_body *rb = m_rigid_bodies.m_first; rb; rb = rb->m_next_T_internal)
        rb->m_flags |= rigid_body::FLAG_COLLISION_PROLOG;
    m_in_collision = true;
    for (rigid_body *rb = m_rigid_bodies.m_first; rb; rb = rb->m_next_T_internal)
    {
        rb->collision_prolog(deltaT);
        rb->m_largest_vel_sq = 0.0f;
    }
    for (user_rigid_body *rb = m_user_rigid_bodies.m_first; rb; rb = rb->m_next_T_internal)
        rb->user_collision_prolog(deltaT);
    if (m_collision_callback)
        m_collision_callback();
    else
        collide();
    m_in_collision = false;

    phys_memory_heap scratch;
    scratch.set_buffer(m_scratch_buffer, m_scratch_size);
    delete_old_contacts();
    sort_contacts(&scratch);
    scratch.reset();

    int maxSteps;
    rigid_body *partitions = make_partitions(&scratch, deltaT, &maxSteps);
    list_constraint_solver solver;
    solver.m_first_id = m_tick;
    solver.m_end_id = m_tick + maxSteps;
    solver.m_max_vel_iters = m_max_vel_iters;
    solver.m_max_vel_pos_iters = m_max_vel_pos_iters;
    for (rigid_body *partition = partitions; partition; partition = partition->m_next_partition)
        solver.solve_partition(&scratch, partition);
    m_tick = solver.m_end_id;

    for (user_rigid_body *rb = m_user_rigid_bodies.m_first; rb; rb = rb->m_next_T_internal)
    {
        rb->m_flags &= ~(uint32_t)rigid_body::FLAG_COLLISION_PROLOG;
        rb->m_mat = last ? *rb->m_dictator : rb->m_next_mat; // jb_mp_s: 0x101238B0 and 0x10123840
    }
    m_contact_heap ^= 1;
    m_contact_heaps[m_contact_heap].reset();
}

// jb_mp_s: 0x101B3B40
void physics_system::frame_advance(float deltaT)
{
    int steps = (int)(deltaT / m_max_delta_t);
    if (steps < 1)
        steps = 1;
    if (deltaT / (float)steps > m_max_delta_t)
        ++steps;

    for (rigid_body *rb = m_rigid_bodies.m_first; rb; rb = rb->m_next_T_internal)
    {
        rb->m_force_sum *= 1.0f / deltaT;
        rb->m_torque_sum *= 1.0f / deltaT;
    }
    for (user_rigid_body *rb = m_user_rigid_bodies.m_first; rb; rb = rb->m_next_T_internal)
    {
        if (!(rb->m_flags & rigid_body::FLAG_USER_NO_MOVE))
            phys_calc_velocities(rb->m_mat, *rb->m_dictator, deltaT, rb->m_t_vel, rb->m_a_vel);
    }
    for (rigid_body_constraint_distance *c = m_distances.m_first; c; c = c->m_next_T_internal)
        c->outer_prolog_update(deltaT);
    for (rigid_body_constraint_angular_actuator *c = m_angular_actuators.m_first; c; c = c->m_next_T_internal)
        c->outer_prolog_update(deltaT);

    for (int i = 0; i < steps; ++i)
        step(deltaT / (float)steps, i + 1 == steps);

    for (rigid_body *rb = m_rigid_bodies.m_first; rb; rb = rb->m_next_T_internal)
    {
        rb->m_force_sum = {};
        rb->m_torque_sum = {};
    }
    for (rigid_body_constraint_distance *c = m_distances.m_first; c; c = c->m_next_T_internal)
        c->outer_epilog_update();
    for (rigid_body_constraint_angular_actuator *c = m_angular_actuators.m_first; c; c = c->m_next_T_internal)
        c->outer_epilog_update();
    m_broad_phase.free_unused();
}

// ---- removal ----

template <typename C>
static void destroy_constraints(phys_free_list<C> &list, const rigid_body *rb)
{
    for (C *c = list.m_first; c;)
    {
        C *next = c->m_next_T_internal;
        if (c->b1 == rb || c->b2 == rb)
            list.remove(c);
        c = next;
    }
}

// jb_mp_s: 0x101B6DA0
void physics_system::destroy_all_constraints(const rigid_body *rb)
{
    destroy_constraints(m_points, rb);
    destroy_constraints(m_hinges, rb);
    destroy_constraints(m_distances, rb);
    destroy_constraints(m_ragdolls, rb);
    destroy_constraints(m_angular_actuators, rb);
    for (rigid_body_constraint_contact *c = m_contacts.m_first; c;)
    {
        rigid_body_constraint_contact *next = c->m_next_T_internal;
        if (c->b1 == rb || c->b2 == rb)
            destroy_contact(c);
        c = next;
    }
}

void physics_system::destroy_rigid_body(rigid_body *rb)
{
    destroy_all_constraints(rb);
    m_rigid_bodies.remove(rb);
}

void physics_system::destroy_user_rigid_body(user_rigid_body *rb)
{
    destroy_all_constraints(rb);
    m_user_rigid_bodies.remove(rb);
}

} // namespace qos
