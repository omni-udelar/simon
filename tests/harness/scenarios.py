"""Facts read from a scenario's demand XML, so tests compare against the file, not a hand-written count."""

from __future__ import annotations

import os
import xml.etree.ElementTree as ET


def _root(xml_path: str | os.PathLike) -> ET.Element:
    return ET.parse(xml_path).getroot()


def demand_count(xml_path: str | os.PathLike) -> int:
    """Number of ``<demand>`` elements (set-up requests)."""
    return len(_root(xml_path).findall(".//demand"))


def off_demand_count(xml_path: str | os.PathLike) -> int:
    """Number of ``<offDemand>`` elements (tear-down requests)."""
    return len(_root(xml_path).findall(".//offDemand"))
