#include "cch/cch_graph.hpp"
#include <cassert>
#include <iostream>
#include <vector>

using namespace catchup;

namespace {

TravelTimeProfile const_profile(Duration d) {
    return TravelTimeProfile({{0.0, d}});
}

} // namespace

int main() {
    // 1. Verify 16-byte Expansion struct and factory helpers
    static_assert(sizeof(Expansion) == 16, "Expansion must be 16 bytes");
    Expansion e_orig = Expansion::make_original(7, 120.0);
    assert(e_orig.is_original());
    assert(!e_orig.is_triangle());
    assert(e_orig.first_arc == 7);
    assert(e_orig.second_arc == INVALID_ARC);
    assert(e_orig.start_time == 120.0);

    Expansion e_tri = Expansion::make_triangle(3, 4, 300.0);
    assert(e_tri.is_triangle());
    assert(!e_tri.is_original());
    assert(e_tri.first_arc == 3);
    assert(e_tri.second_arc == 4);
    assert(e_tri.start_time == 300.0);

    // 2. Build CCH on a 4-node cycle: 0 <-> 1, 0 <-> 2, 1 -> 3, 2 -> 3
    // Contraction order: [0, 1, 2, 3]
    // Contracting 0 adds fill-in edge {1, 2}, creating lower triangle {1, 0, 2}!
    // And triangle {1, 2, 3} has lower triangle w=2? No, edge {1, 3} has rank[1]<rank[3],
    // wait: edge {2, 3} has rank[2]<rank[3], so for edge {2, 3}, w=1 is NOT lower than 2.
    // For edge {1, 2}, w=0 IS lower than 1 and 2 -> lower triangle {1, 0, 2}.
    TimeDependentGraph g(4);
    ArcId a01 = g.add_arc(0, 1, const_profile(10.0));
    ArcId a10 = g.add_arc(1, 0, const_profile(12.0));
    ArcId a02 = g.add_arc(0, 2, const_profile(15.0));
    ArcId a20 = g.add_arc(2, 0, const_profile(14.0));
    ArcId a13 = g.add_arc(1, 3, const_profile(20.0));
    ArcId a23 = g.add_arc(2, 3, const_profile(5.0));

    std::vector<NodeId> order = {0, 1, 2, 3};
    CCHGraph cch = CCHGraph::build(g, order);

    assert(cch.num_nodes() == 4);
    // Original undirected edges: {0,1}, {0,2}, {1,3}, {2,3} + fill-in {1,2} = 5 edges (10 directed arcs)
    assert(cch.num_edges() == 5);
    assert(cch.num_arcs() == 10);

    for (std::size_t r = 0; r < 4; ++r) {
        assert(cch.node_at_rank(r) == order[r]);
        assert(cch.rank_of(order[r]) == r);
    }

    // Verify original arc mapping
    ArcId cch_01 = cch.find_arc(0, 1);
    ArcId cch_10 = cch.find_arc(1, 0);
    assert(cch_01 != INVALID_ARC && CCHGraph::is_upward(cch_01));
    assert(cch_10 != INVALID_ARC && CCHGraph::is_downward(cch_10));
    assert(CCHGraph::reverse_arc(cch_01) == cch_10);
    assert(cch.arc(cch_01).orig_arc == a01);
    assert(cch.arc(cch_10).orig_arc == a10);

    ArcId cch_02 = cch.find_arc(0, 2);
    ArcId cch_20 = cch.find_arc(2, 0);
    assert(cch.arc(cch_02).orig_arc == a02);
    assert(cch.arc(cch_20).orig_arc == a20);

    ArcId cch_13 = cch.find_arc(1, 3);
    ArcId cch_23 = cch.find_arc(2, 3);
    assert(cch.arc(cch_13).orig_arc == a13);
    assert(cch.arc(cch_23).orig_arc == a23);

    // Fill-in edge {1, 2} has no original arc in G
    ArcId cch_12 = cch.find_arc(1, 2);
    ArcId cch_21 = cch.find_arc(2, 1);
    assert(cch_12 != INVALID_ARC && CCHGraph::is_upward(cch_12));
    assert(cch_21 != INVALID_ARC && CCHGraph::is_downward(cch_21));
    assert(cch.arc(cch_12).orig_arc == INVALID_ARC);
    assert(cch.arc(cch_21).orig_arc == INVALID_ARC);

    // Verify non-existent arc
    assert(cch.find_arc(0, 3) == INVALID_ARC);

    // Verify lower triangles of fill-in edge {1, 2} -> should be {w = 0}
    std::size_t edge_12 = CCHGraph::edge_of(cch_12);
    auto tris_12 = cch.lower_triangles(edge_12);
    assert(tris_12.size() == 1);
    assert(tris_12[0].w == 0);
    assert(tris_12[0].down_uw == cch_10);
    assert(tris_12[0].up_wv == cch_02);
    assert(tris_12[0].down_vw == cch_20);
    assert(tris_12[0].up_wu == cch_01);

    // Verify lower triangles of {2, 3} -> should contain {w = 1} (since rank[1] < rank[2] < rank[3])
    std::size_t edge_23 = CCHGraph::edge_of(cch_23);
    auto tris_23 = cch.lower_triangles(edge_23);
    assert(tris_23.size() == 1);
    assert(tris_23[0].w == 1);
    assert(tris_23[0].down_uw == cch_21);
    assert(tris_23[0].up_wv == cch_13);

    std::cout << "test_cch_graph passed! (edges=" << cch.num_edges()
              << ", arcs=" << cch.num_arcs() << ")\n";
    return 0;
}
