//
// OMNeT Optical Network Simulator
//

#include "XMLAux.h"

#include "inet/common/XMLUtils.h"

cXMLElement *copyXMLElement(cXMLElement *original)
{
    if (!original)
        return nullptr;

    // Create new element with same tag name
    cXMLElement *copy = new cXMLElement(original->getTagName(), nullptr);

    // Copy attributes
    for (auto &attr : original->getAttributes()) {
        copy->setAttribute(attr.first.c_str(), attr.second.c_str());
    }

    // Copy node value if it exists
    const char *nodeValue = original->getNodeValue();
    if (nodeValue) {
        copy->setNodeValue(nodeValue);
    }

    // Recursively copy children
    for (cXMLElement *child = original->getFirstChild(); child; child = child->getNextSibling()) {
        cXMLElement *childCopy = copyXMLElement(child);
        copy->appendChild(childCopy);
    }

    return copy;
}
