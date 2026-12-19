#ifndef SEED_CONTROL_HPP
#define SEED_CONTROL_HPP

#include <string>
#include <vector>

// Internal, local-only coordination used by `client load` to identify its
// initial seed phase. This never changes the network protocol.
std::string seedMarkerPath(int serverPort);

bool beginSeedMarkers(const std::vector<int>& ports, std::string& error);
void endSeedMarkers(const std::vector<int>& ports);

// Returns true only while the load client that created the marker is alive.
bool isSeedPhaseActive(int serverPort);

#endif
