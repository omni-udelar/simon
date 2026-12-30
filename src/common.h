#include "oos_features.h"
#ifndef COMMON_H_
#define COMMON_H_

#include "string"
#include "unordered_map"

// OpenROADM link types
enum LinkType {
    ADD,
    DROP,
    EXPRESS,
    TURNBACK
};

inline const char* linkTypeToString(LinkType type) {
    switch (type) {
        case ADD:       return "add";
        case DROP:      return "drop";
        case EXPRESS:    return "express";
        case TURNBACK:   return "turnback";
        default:         return "unknown";
    }
}

inline LinkType stringToLinkType(const std::string &s) {
    if (s == "add")        return ADD;
    if (s == "drop")       return DROP;
    if (s == "express")    return EXPRESS;
    if (s == "turnback")   return TURNBACK;
    return EXPRESS; // default
}

enum PortDirection {
    IN,
    OUT
};

#endif /* COMMON_H_ */
