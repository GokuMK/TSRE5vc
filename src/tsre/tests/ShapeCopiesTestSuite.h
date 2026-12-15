#pragma once

namespace TsreTests {
// Copies within a shape (task renderer 58): a packet with copies against a
// packet each, in every plan the queue makes (views, limits, shadow maps,
// lamps, cars, lights, motion), and the packets a glTF shape makes of nodes
// sharing a mesh.
int runShapeCopiesSuite(bool verbose);
}
