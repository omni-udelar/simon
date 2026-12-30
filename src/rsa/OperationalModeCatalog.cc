#include "rsa/OperationalModeCatalog.h"
#include "rsa/OperationalMode.h"
#include <fstream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <omnetpp.h>

using namespace omnetpp;

namespace {

const cValue &field(const cValueMap *entry, const char *key, const std::string &mode)
{
    if (!entry->containsKey(key))
        throw cRuntimeError("operational-mode catalogue: mode '%s' has no '%s'", mode.c_str(), key);
    return entry->get(key);
}

double number(const cValueMap *entry, const char *key, const std::string &mode)
{
    return field(entry, key, mode).doubleValue();
}

std::vector<double> numbers(const cValueMap *curve, const char *key, const std::string &mode)
{
    auto *array = dynamic_cast<cValueArray *>(field(curve, key, mode).objectValue());
    if (!array)
        throw cRuntimeError("operational-mode catalogue: mode '%s': '%s' is not an array", mode.c_str(), key);
    std::vector<double> values;
    for (int i = 0; i < array->size(); i++)
        values.push_back(array->get(i).doubleValue());
    return values;
}

PenaltyCurve curve(const cValueMap *entry, const char *key, const std::string &mode)
{
    auto *map = dynamic_cast<cValueMap *>(field(entry, key, mode).objectValue());
    if (!map)
        throw cRuntimeError("operational-mode catalogue: mode '%s': '%s' is not an object", mode.c_str(), key);
    PenaltyCurve c{numbers(map, "upToBoundary", mode), numbers(map, "penaltyDb", mode)};
    if (c.upToBoundary.size() != c.penaltyDb.size() || c.upToBoundary.empty())
        throw cRuntimeError("operational-mode catalogue: mode '%s': '%s' needs as many penalties as boundaries", mode.c_str(), key);
    return c;
}

}  // namespace

void loadOperationalModeCatalogue(const std::string &path)
{
    resetOperationalModes();
    if (path.empty())
        return;
    std::ifstream file(path);
    if (!file)
        throw cRuntimeError("operational-mode catalogue: cannot read '%s'", path.c_str());
    std::stringstream text;
    text << file.rdbuf();

    cDynamicExpression expr;
    expr.parse(text.str().c_str());
    cValue value = expr.evaluate();
    std::unique_ptr<cObject> owner(value.objectValue());
    auto *array = dynamic_cast<cValueArray *>(value.objectValue());
    if (!array)
        throw cRuntimeError("operational-mode catalogue '%s': not a JSON array", path.c_str());

    for (int i = 0; i < array->size(); i++) {
        auto *entry = dynamic_cast<cValueMap *>(array->get(i).objectValue());
        if (!entry)
            throw cRuntimeError("operational-mode catalogue '%s': entry %d is not an object", path.c_str(), i);
        OperationalMode mode;
        mode.name = field(entry, "name", "#" + std::to_string(i)).stdstringValue();
        mode.rateGbps = number(entry, "rateGbps", mode.name);
        mode.modulation = field(entry, "modulation", mode.name).stdstringValue();
        mode.baudRate = number(entry, "baudRate", mode.name);
        mode.channelSpacingGHz = number(entry, "channelSpacingGHz", mode.name);
        mode.minRxOsnrTolerance = number(entry, "minRxOsnrTolerance", mode.name);
        mode.refRxPowerDbm = number(entry, "refRxPowerDbm", mode.name);
        mode.txOsnr = number(entry, "txOsnr", mode.name);
        mode.preFecBerLimit = number(entry, "preFecBerLimit", mode.name);
        mode.minRxPowerDbm = number(entry, "minRxPowerDbm", mode.name);
        mode.maxRxPowerDbm = number(entry, "maxRxPowerDbm", mode.name);
        mode.chromaticDispersion = curve(entry, "chromaticDispersion", mode.name);
        mode.pmd = curve(entry, "pmd", mode.name);
        mode.rxPower = curve(entry, "rxPower", mode.name);
        mode.openRoadm = false;
        try {
            addOperationalMode(mode);
        }
        catch (const std::invalid_argument &e) {
            throw cRuntimeError("operational-mode catalogue '%s': %s", path.c_str(), e.what());
        }
    }
}
