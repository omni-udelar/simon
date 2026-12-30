#!/usr/bin/env python3
"""
Dummy ML inference module for the optical simulator (OMNeT++)

This module is a reference and test implementation of the API contract between the
C++ simulator and the machine learning block.
"""

import sys

_model_loaded = False
_model_path = ""

def load(model_path: str) -> None:
    """
    Loads the trained model/pipeline into memory, once, at the start of the simulation.
    """
    global _model_loaded, _model_path
    _model_path = model_path
    _model_loaded = True
    print(f"[dummy] Model loaded from: {model_path}", file=sys.stderr)

def predict(features: dict) -> float:
    """
    Takes the dict with the 9 features of a candidate and returns the probability that the
    proposed lightpath is feasible (from 0.0 to 1.0).

    Parameters expected in 'features':
        - length_km (float): Total accumulated length of the route in km.
        - hops (int): Number of hops (links) of the route.
        - rate_gbps (float): Bit rate requested by the demand in Gbps.
        - num_slots (int): Number of frequency slots (12.5 GHz each).
        - start_slot (int): Index of the first slot (0 - 343).
        - launch_power_dbm (float): Transmission power of the transponder in dBm.
        - occ_max_net (float): Highest spectral occupancy of a link in the network (0.0 - 1.0).
        - slots_used_net (int): Total slots occupied in the whole network.
        - modulation_format (str): Modulation format ('BPSK', 'QPSK', '8QAM', '16QAM').

    Returns:
        float: Probability of feasibility (P >= threshold -> feasible).
    """
    length_km = float(features.get("length_km", 0.0))
    mod = str(features.get("modulation_format", "QPSK"))
    occ_max = float(features.get("occ_max_net", 0.0))

    # Toy heuristic for testing (mimics feasibility falling with distance and modulation):
    max_reach = {
        "BPSK": 4000.0,
        "QPSK": 2000.0,
        "8QAM": 1000.0,
        "16QAM": 500.0
    }.get(mod, 1000.0)

    # Congestion penalty
    effective_reach = max_reach * (1.0 - 0.3 * occ_max)

    if length_km <= effective_reach * 0.7:
        prob = 0.95
    elif length_km <= effective_reach:
        prob = 0.85 - 0.35 * ((length_km - effective_reach * 0.7) / (effective_reach * 0.3))
    else:
        prob = 0.10

    return float(max(0.0, min(1.0, prob)))


if __name__ == "__main__":
    # Quick local test
    load("dummy_model.joblib")
    sample_feat = {
        "length_km": 350.0,
        "hops": 3,
        "rate_gbps": 100.0,
        "num_slots": 4,
        "start_slot": 12,
        "launch_power_dbm": 0.0,
        "occ_max_net": 0.25,
        "slots_used_net": 48,
        "modulation_format": "16QAM"
    }
    p = predict(sample_feat)
    print(f"Test prediction: P(feasible) = {p:.4f}")
