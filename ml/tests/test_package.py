import json
from pathlib import Path

import numpy as np
import onnx
import pytest
from onnx import TensorProto, helper

from lightpath_clf import contract, package
from lightpath_clf.config import apply_overrides, load_config
from lightpath_clf.inference import surrogate
from lightpath_clf.persistence import save_model
from lightpath_clf.training.trainer import run_training

CONFIGS = Path(__file__).resolve().parent.parent / "configs"

CANDIDATE = {
    "length_km": 240.0, "hops": 4, "rate_gbps": 200.0, "num_slots": 6, "start_slot": 10,
    "launch_power_dbm": 0.0, "occ_max_net": 0.3, "slots_used_net": 500,
    "modulation_format": "8QAM",
}


def _train_and_save(destination: Path, config: str, **overrides) -> Path:
    cfg = apply_overrides(load_config(CONFIGS / config), {"training.cv_folds": 2, **overrides})
    pipeline, results = run_training(cfg)
    return save_model(pipeline, cfg.data, results, results["X_test"],
                      output_dir=destination, run_name="run")


@pytest.fixture(scope="module")
def logreg(tmp_path_factory) -> Path:
    return _train_and_save(tmp_path_factory.mktemp("logreg"), "omnet_logreg.yml")


@pytest.mark.parametrize("config", ["omnet_logreg.yml", "omnet_svm.yml"])
def test_the_package_matches_the_pipeline(tmp_path, config):
    cfg = apply_overrides(load_config(CONFIGS / config), {"training.cv_folds": 2})
    pipeline, results = run_training(cfg)
    run = save_model(pipeline, cfg.data, results, results["X_test"], output_dir=tmp_path, run_name="run")

    assert {p.name for p in run.iterdir()} == {"model.onnx", "model.json", "metadata.json"}
    model = package.Model(run)
    X = results["X_test"]
    np.testing.assert_allclose(model.predict_proba(X), pipeline.predict_proba(X), atol=1e-4)


def test_the_manifest_declares_features_and_vocabulary(logreg):
    manifest = json.loads((logreg / "model.json").read_text())
    assert manifest["features"] == list(contract.FEATURES)
    assert set(manifest["categories"]["modulation_format"]) >= {"QPSK", "8QAM", "16QAM"}


def test_surrogate_gives_the_same_as_the_package(logreg):
    surrogate.load(str(logreg))
    p = surrogate.predict(dict(CANDIDATE))
    assert 0.0 <= p <= 1.0
    assert p == pytest.approx(package.Model(logreg).probability(CANDIDATE))


def test_a_subset_of_features_gets_the_full_dict(tmp_path):
    run = _train_and_save(
        tmp_path, "omnet_logreg.yml",
        **{"data.numeric_features": ["length_km", "hops", "rate_gbps"]},
    )
    model = package.Model(run)
    assert model.features == ["length_km", "hops", "rate_gbps", "modulation_format"]

    surrogate.load(str(run))
    assert 0.0 <= surrogate.predict(dict(CANDIDATE)) <= 1.0


def test_an_unknown_feature_fails_before_training():
    cfg = load_config(CONFIGS / "omnet_logreg.yml")
    cfg.data.numeric_features = [*cfg.data.numeric_features, "margin_db"]
    with pytest.raises(ValueError, match="outside the simulator's contract"):
        run_training(cfg)


def test_a_manifest_with_an_unknown_feature_does_not_open(logreg, tmp_path):
    copy = tmp_path / "copy"
    copy.mkdir()
    (copy / "model.onnx").write_bytes((logreg / "model.onnx").read_bytes())
    manifest = json.loads((logreg / "model.json").read_text())
    manifest["features"].append("margin_db")
    (copy / "model.json").write_text(json.dumps(manifest))

    with pytest.raises(ValueError, match="outside the simulator's contract"):
        package.Model(copy)


def test_a_folder_without_a_manifest_is_not_a_package(tmp_path):
    with pytest.raises(FileNotFoundError, match="model.json"):
        package.Model(tmp_path)


def test_an_external_model_with_a_single_input_matrix(tmp_path):
    """
    The PyTorch or XGBoost convention: one [N, k] input and the probability as [N, 1].
    Here the graph is sigmoid(X · w), built by hand.
    """
    w = np.array([[-0.01], [2.0]], dtype=np.float32)
    graph = helper.make_graph(
        [
            helper.make_node("MatMul", ["X", "w"], ["z"]),
            helper.make_node("Sigmoid", ["z"], ["p"]),
        ],
        "external",
        [helper.make_tensor_value_info("X", TensorProto.FLOAT, [None, 2])],
        [helper.make_tensor_value_info("p", TensorProto.FLOAT, [None, 1])],
        [helper.make_tensor("w", TensorProto.FLOAT, [2, 1], w.ravel())],
    )
    # by default onnx writes a newer IR version than onnxruntime reads.
    onnx_model = helper.make_model(graph, opset_imports=[helper.make_opsetid("", 17)], ir_version=10)
    onnx.save(onnx_model, tmp_path / "model.onnx")
    package.write_manifest(
        tmp_path, ["length_km", "modulation_format"],
        {"modulation_format": ["QPSK", "8QAM", "16QAM"]}, output="p", source="test",
    )

    model = package.Model(tmp_path)
    # 8QAM is index 1 of the vocabulary
    expected = 1 / (1 + np.exp(-(-0.01 * 240.0 + 2.0 * 1)))
    assert model.probability(CANDIDATE) == pytest.approx(expected, rel=1e-5)
