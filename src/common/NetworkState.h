// NetworkState.h
#pragma once
#include <map>
#include <vector>
#include "rsa/RSATypes.h"

struct NetworkState {
    // demandId -> list of links used by that demand
    std::map<int, std::vector<Link>> demandAllocated;

    // demandId -> original PathSteps for teardown
    std::map<int, std::vector<PathStep>> demandPathSteps;
};
