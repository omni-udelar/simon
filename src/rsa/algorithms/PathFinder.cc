#include "rsa/algorithms/PathFinder.h"
#include <queue>
#include <limits>
#include <set>
#include <algorithm>
#include <map>

NodePortSpec PathFinder::parseNodePortSpec(const std::string& spec)
{
    NodePortSpec result;
    result.nodeName = spec;

    auto dotPos = spec.rfind('.');
    if (dotPos != std::string::npos && dotPos + 1 < spec.size()) {
        std::string portStr = spec.substr(dotPos + 1);
        try {
            size_t idx = 0;
            int port = std::stoi(portStr, &idx);
            if (idx == portStr.size()) {
                result.portIndex = port;
                result.nodeName = spec.substr(0, dotPos);
            }
        } catch (...) {
            // Invalid port number, keep full string as node name
        }
    }
    return result;
}

CandidatePath PathFinder::dijkstra(
        const std::string& src,
        const std::string& dst,
        TopologyData* topo,
        const std::vector<Link*>& excludedLinks,
        int srcPort)
{
    CandidatePath result;
    if (!topo) return result;

    std::map<std::string, double> dist;
    std::map<std::string, Link*> parentLink;
    std::map<std::string, std::string> parentNode;

    // Initialize distances
    for (const auto& kv : topo->nodes) {
        dist[kv.first] = std::numeric_limits<double>::infinity();
    }

    // Safety check if src/dst exist
    if (dist.find(src) == dist.end() || dist.find(dst) == dist.end()) return result;

    dist[src] = 0.0;

    using Q = std::pair<double, std::string>;
    std::priority_queue<Q, std::vector<Q>, std::greater<Q>> pq;
    pq.push({0.0, src});

    // To speed up containment checks
    std::set<Link*> excludedSet(excludedLinks.begin(), excludedLinks.end());

    std::string expectedSrcGate;
    if (srcPort >= 0)
        expectedSrcGate = "lineOut[" + std::to_string(srcPort) + "]";

    while (!pq.empty()) {
        auto [d, u] = pq.top(); pq.pop();

        if (d > dist[u]) continue;
        if (u == dst) break;

        for (Link* l : topo->adj[u]) {
            // Check exclusion
            if (excludedSet.count(l)) continue;

            // Controller view of the network: links reported out of service and
            // nodes reported down are not routable
            if (l->operState == LinkOperState::OUT_OF_SERVICE) continue;
            if (!topo->isNodeUp(l->dstModule)) continue;

            // Source port constraint: only allow matching lineOut port from src
            if (srcPort >= 0 && u == src && l->srcGate != expectedSrcGate)
                continue;

            const std::string& v = l->dstModule;
            double newDist = d + l->length;

            if (newDist < dist[v]) {
                dist[v] = newDist;
                parentLink[v] = l;
                parentNode[v] = u;
                pq.push({newDist, v});
            }
        }
    }

    if (dist[dst] == std::numeric_limits<double>::infinity()) {
        return result; // No path
    }

    // Reconstruct path
    std::string curr = dst;
    std::vector<Link*> pathLinks;
    std::vector<std::string> pathNodes;
    pathNodes.push_back(curr);

    while (curr != src) {
        Link* l = parentLink[curr];
        pathLinks.push_back(l);
        curr = parentNode[curr];
        pathNodes.push_back(curr);
    }

    std::reverse(pathLinks.begin(), pathLinks.end());
    std::reverse(pathNodes.begin(), pathNodes.end());

    result.links = pathLinks;
    result.nodes = pathNodes;
    result.totalLengthKm = dist[dst];
    result.hops = (int)pathLinks.size();

    return result;
}

std::vector<CandidatePath> PathFinder::findKShortestPaths(
        const std::string& src,
        const std::string& dst,
        int K,
        TopologyData* topo,
        int srcPort,
        int dstPort)
{
    std::vector<CandidatePath> A;

    // Build base excluded links for destination port constraint:
    // exclude all incoming links to dst that do NOT match the requested lineIn port.
    std::vector<Link*> baseExcludedLinks;
    if (dstPort >= 0) {
        std::string expectedDstGate = "lineIn[" + std::to_string(dstPort) + "]";
        for (const auto& linkPtr : topo->allLinks) {
            if (linkPtr->dstModule == dst && linkPtr->dstGate != expectedDstGate) {
                baseExcludedLinks.push_back(linkPtr.get());
            }
        }
    }

    // 1. Determine the shortest path
    CandidatePath p0 = dijkstra(src, dst, topo, baseExcludedLinks, srcPort);
    if (p0.links.empty()) return A;

    A.push_back(p0);

    // Set to avoid duplicates in A
    auto isDuplicate = [&](const CandidatePath& p) {
        for (const auto& existing : A) {
            if (existing.links == p.links) return true;
        }
        return false;
    };

    // Priority queue for potential paths B: {cost, CandidatePath}
    // We need a custom comparator
    auto comp = [](const CandidatePath& a, const CandidatePath& b) {
        return a.totalLengthKm > b.totalLengthKm;
    };
    std::priority_queue<CandidatePath, std::vector<CandidatePath>, decltype(comp)> accumulatedB(comp);

    for (int k = 1; k < K; ++k) {
        // The previous shortest path is A[k-1]
        const CandidatePath& previousPath = A[k-1];

        // Spur node ranges from 0 to size-2 (last node is target, no outgoing links)
        for (size_t i = 0; i < previousPath.links.size(); ++i) {

            std::string spurNode = previousPath.nodes[i];
            std::vector<Link*> rootPath(previousPath.links.begin(), previousPath.links.begin() + i);

            std::vector<Link*> excludedLinks = baseExcludedLinks;

            // Remove links that are part of other shortest paths which share the same root path
            for (const auto& p : A) {
                if (p.links.size() > i &&
                    std::equal(rootPath.begin(), rootPath.end(), p.links.begin())) {
                    excludedLinks.push_back(p.links[i]);
                }
            }

            // Remove the root-path nodes (all but the spur node) from the spur graph,
            // so the spur path cannot loop back through them
            for (size_t r = 0; r < i; ++r) {
                for (const auto& linkPtr : topo->allLinks) {
                    if (linkPtr->dstModule == previousPath.nodes[r])
                        excludedLinks.push_back(linkPtr.get());
                }
            }

            // The lineOut constraint belongs to the source transponder only; a spur
            // node further along the root path leaves through its own degree gates.
            int spurSrcPort = (spurNode == src) ? srcPort : -1;
            CandidatePath spurPath = dijkstra(spurNode, dst, topo, excludedLinks, spurSrcPort);

            if (!spurPath.links.empty()) {
                // Total path = rootPath + spurPath
                CandidatePath totalPath;
                totalPath.links = rootPath;
                totalPath.links.insert(totalPath.links.end(), spurPath.links.begin(), spurPath.links.end());

                // Reconstruct nodes
                totalPath.nodes = previousPath.nodes;
                totalPath.nodes.resize(i + 1); // Keep up to spurNode
                // append spur path nodes (skipping first one which is spurNode)
                totalPath.nodes.insert(totalPath.nodes.end(), spurPath.nodes.begin() + 1, spurPath.nodes.end());

                // Recalc metrics
                totalPath.totalLengthKm = 0;
                for (auto* l : totalPath.links) totalPath.totalLengthKm += l->length;
                totalPath.hops = (int)totalPath.links.size();

                accumulatedB.push(totalPath);
            }
        }

        if (accumulatedB.empty()) break;

        // Extract best from B
        while (!accumulatedB.empty()) {
            CandidatePath bestCandidate = accumulatedB.top();
            accumulatedB.pop();

            if (!isDuplicate(bestCandidate)) {
                A.push_back(bestCandidate);
                break;
            }
        }
        // B held only duplicates: no k-th path, and A[k] (the next iteration's previous
        // path) does not exist
        if ((int)A.size() <= k) break;
    }

    return A;
}
