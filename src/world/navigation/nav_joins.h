#pragma once

// Port of SkyNet.Game/Navigation/NavJoins.cs: cuts the false joins of a linked
// mesh: neighbour links whose two polygons' surfaces lie more than the agent's
// step apart along the edge they share. Detour joins tiles when the border
// edges' heights differ by under twice the climb (or cross), so a street and a
// deck 130-160 up meet at a tile border (MAP.605's overpass); within a tile the
// coarse polygon can hide it too.
//
//   deck ═════════╗          the shared edge, sampled at five points:
//                 ║ 150 u     |surface(A) − surface(B)| > step anywhere ─► cut A→B and B→A
//   street ───────╨──────
//
// Detour links on every addTile, so the cut runs after each bake pass and each
// load. A cut edge is open (no link on it), and nav_drops may then link it as
// a drop or a climb. Like nav_recast.h, it names Detour only by a forward
// declaration.

class dtNavMesh;
struct dtMeshTile;
struct dtPoly;

namespace skynet::navigation::nav_joins {

/// Cuts `nav`'s joins steeper than `step`; how many links went.
int cut(dtNavMesh& nav, float step);

/// Edge `edge` of `poly` keeps a neighbour link (not open).
bool linked(const dtMeshTile& tile, const dtPoly& poly, int edge);

}  // namespace skynet::navigation::nav_joins
