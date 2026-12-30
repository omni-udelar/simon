//
// OMNeT Optical Network Simulator
//

#include "elementAccess.h"

#include <cctype>
#include <string>

double getTransceiverTxPowerDbm(const std::string &transponderName, int portIdx, cModule *context)
{
    cModule *transponder = context->findModuleByPath(transponderName.c_str());
    cModule *transceiver = transponder->getSubmodule("transceiver", portIdx);
    cModule *tx = transceiver->getSubmodule("tx");

    return tx->par("txPower").doubleValueInUnit("dBm");
}

std::string extractIndex(const std::string &gate)
{
    size_t l = gate.find('['), r = gate.find(']');
    if (l != std::string::npos && r != std::string::npos && r > l + 1)
        return gate.substr(l + 1, r - l - 1);
    return "0"; // default to port 0 if no index found
};

std::string transceiverUidKey(const std::string &transponderName, int portIdx)
{
    return transponderName + ":" + std::to_string(portIdx);
}

std::string makeTransceiverUid(const std::string &transponderName, int portIdx)
{
    return "trx " + transceiverUidKey(transponderName, portIdx);
}

std::string transceiverKeyToModulePath(const std::string &key)
{
    size_t colon = key.rfind(':');
    if (colon == std::string::npos || colon + 1 >= key.size())
        return key;
    for (size_t i = colon + 1; i < key.size(); i++) {
        if (!isdigit((unsigned char)key[i]))
            return key;
    }
    return key.substr(0, colon);
}

std::string makeFiberUid(cModule *src, const std::string &srcGate, cModule *dst, const std::string &dstGate)
{
    if (src == nullptr || dst == nullptr)
        throw cRuntimeError("makeFiberUid: fiber end module not found");
    int fibers = 0;
    for (cModule::GateIterator it(src); !it.end(); ++it) {
        cGate *next = (*it)->getType() == cGate::OUTPUT ? (*it)->getNextGate() : nullptr;
        if (next != nullptr && next->getOwnerModule() == dst)
            fibers++;
    }
    std::string a = src->getFullName(), b = dst->getFullName();
    if (fibers > 1) {
        a += ":" + extractIndex(srcGate);
        b += ":" + extractIndex(dstGate);
    }
    return "fiber (" + a + " \xe2\x86\x92 " + b + ")";
}
