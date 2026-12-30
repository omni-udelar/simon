#pragma once
#include <string>

/**
 * Resets the operational modes to the OpenROADM ones and adds the modes of a catalogue file:
 * a JSON array of objects with the fields of OperationalMode (see docs/specification-sources.md).
 * An empty path adds none.
 */
void loadOperationalModeCatalogue(const std::string &path);
