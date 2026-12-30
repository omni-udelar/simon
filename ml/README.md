# Machine learning in SimON

SimON can use a machine learning model to decide whether a candidate lightpath is feasible, instead of evaluating it with GNPy.
This directory holds `lightpath-clf`, the Python package that trains those models and runs them inside the simulator.

The workflow has three steps:

1. The simulator evaluates candidate lightpaths with GNPy and records them as a **dataset**.
2. `lightpath-clf` **trains** a binary classifier on the dataset and exports it to ONNX.
3. The controller loads the model and uses it for **admission**.

Models trained with other tools can be used too, if they are packaged in the [model format](#model-format).

## Quick start

Run these commands inside `opp_env shell`, from the repository root:

```bash
ons topology TestML                          # generate the network
ons dataset --topology TestML                # simulate with GNPy and record a dataset
ons import                                   # convert it to CSV
ons train --model svm                        # train a model: svm or logreg
ons demands --topology TestML --seed 99      # new traffic, not used in training
ons infer --topology TestML --demands 001    # simulate with the model instead of GNPy
```

`ons demands` prints the id to pass to `ons infer`.
`ons run --topology TestML` runs `dataset`, `import` and `train` in one go.

## Datasets

`ons dataset` runs one simulation per combination of `--seeds`, `--arrival-rates`, `--holding-times` and `--durations`, each a comma-separated list.
`--demands` simulates existing demand sets instead.
The results are joined in `ml_dataset/<RUN_ID>/`:

| File | Contents |
|---|---|
| `requests_and_globals.csv` | One row per evaluated candidate: request, assigned resources, network state and GNPy label |
| `link_occ.npy` | Spectrum occupancy of each link, one row per candidate |
| `link_gsnr.npy`, `link_ase.npy`, `link_nli.npy` | GSNR, ASE noise and nonlinear interference of each link |
| `link_ids.txt` | Link names, in the column order of the matrices |
| `metadata.json` | Topology, parameters and class balance |

Rejected candidates are recorded too, so the dataset has both classes.

`ons import` converts a batch to `ml/dataset/<RUN_ID>/omnet_dataset.csv`, the file used for training.
It takes the latest batch unless a `RUN_ID` is given.

## Features

The simulator computes these nine features for each candidate. A model can use all of them or a subset, but no others.

| Feature | Type | Meaning |
|---|---|---|
| `length_km` | float | Path length, in km |
| `hops` | int | Path hops |
| `rate_gbps` | float | Requested rate, in Gb/s |
| `num_slots` | int | Assigned 12.5 GHz slots |
| `start_slot` | int | First assigned slot |
| `launch_power_dbm` | float | Launch power, in dBm. Currently always 0 |
| `occ_max_net` | float | Occupancy of the most loaded link, from 0 to 1 |
| `slots_used_net` | int | Occupied slots in the whole network |
| `modulation_format` | string | `QPSK`, `8QAM`, `16QAM` or `BPSK` |

The target column is `feasible`: 1 if GNPy finds the lightpath feasible, 0 if not.
Any other column in the CSV is ignored.

Features reach the model raw, in these units. Scaling and encoding belong inside the model.

## Training

`ons train` uses the latest imported dataset, or the one given with `--dataset <RUN_ID>`.
Two models are available:

- `logreg`: logistic regression
- `svm`: support vector machine with an RBF kernel and calibrated probabilities

Training holds out a test set, cross-validates on the rest, and fits a scikit-learn pipeline that includes the preprocessing.
The settings are in `configs/`: `omnet.yml` has the common ones, and `omnet_logreg.yml` and `omnet_svm.yml` those of each model.
Any setting can be overridden on the command line:

```bash
ons train --model svm model.params.C=10 training.cv_folds=3
ons train --model svm training.search=true      # search the grid in model.param_grid
```

Each run writes two folders with the same id:

```
ml/models/trained/<model>/<id>/
  model.onnx            preprocessing and model
  model.json            manifest
  metadata.json         configuration and metrics

ml/reports/<model>/<id>/
  metrics.json          test set metrics
  confusion_matrix.png
  roc_pr_curves.png
```

Datasets, models and reports are not versioned.

### Adding a model

1. Write a function in `src/lightpath_clf/models/` that takes the parameters and returns a scikit-learn estimator with `predict_proba`.
2. Register it in `src/lightpath_clf/models/registry.py`.
3. Add `configs/omnet_<name>.yml`, with `defaults: omnet.yml` and a `model` section.
4. Run `sh tools/env/bootstrap.sh` to reinstall the package, then `ons train --model <name>`.

The estimator needs a converter in `skl2onnx`. Training fails if the exported model does not reproduce the original.

## Using a model in the simulator

`ons infer` simulates one demand set with a model as the QoT evaluator, by default the last one trained.
Choose another with `--model <folder>`.
It warns when the demand set was also used to train the model.

To configure it in your own `omnetpp.ini`:

```ini
*.controller.gnpyEnabled = false
*.controller.mlSurrogateEnabled = true
*.controller.mlModuleName = "lightpath_clf.inference.surrogate"
*.controller.mlModelPath = absFilePath("path/to/model")
*.controller.mlSurrogateThreshold = 0.8
```

A candidate is admitted if its predicted probability of being feasible reaches `mlSurrogateThreshold`.
A higher threshold accepts fewer infeasible lightpaths, and rejects more feasible ones.
Rejections are reported as `QOT_ML`.

With this setup GNPy does not run, so signal quality does not affect the frames of established lightpaths.
Use it for admission and blocking studies.

### Shadow mode

In shadow mode GNPy makes every decision, and a `logreg` and an `svm` model evaluate the same candidates without affecting the network.
Their probabilities, decisions and evaluation times are written next to the GNPy result, one row per candidate, so they can be compared directly.

Train one of each, then run:

```bash
ons train --model logreg
ons train --model svm
ons shadow --topology TestML --demands 001
```

`ons shadow` takes the last trained model of each kind.
Choose others with `--logreg <folder>` and `--svm <folder>`.

## Model format

The simulator loads a folder with two files, whatever tool trained the model:

```
<folder>/
  model.onnx    the model, with its preprocessing
  model.json    the manifest
```

```json
{
  "format_version": 1,
  "features": ["length_km", "hops", "rate_gbps", "modulation_format"],
  "categories": {"modulation_format": ["16QAM", "8QAM", "QPSK"]},
  "output": "probabilities",
  "source": "free text: where the model comes from"
}
```

- `features`: the features the model uses, in the order it expects them.
- `categories`: the values of each string feature seen in training. The simulator warns when it finds another one.
- `output`: the name of the graph output that holds the probability.

**Inputs.** The graph can take its features in one of two ways:

- One input per feature, with the feature's name and shape `[N, 1]`. This is what `ons train` exports.
- A single `[N, k]` input, with the features in manifest order. String features are passed as their index in `categories`, or -1 if the value is not there.

**Output.** The probability of being feasible, as `[N]`, `[N, 1]`, or `[N, 2]` with that probability in the second column.

### Using an external model

Put the folder in `ml/models/external/<name>/`.
For example, a PyTorch network that takes `[N, k]` and ends in a sigmoid is exported with:

```python
torch.onnx.export(net, torch.zeros(1, k), "model.onnx",
                  input_names=["X"], output_names=["p"],
                  dynamic_axes={"X": {0: "N"}, "p": {0: "N"}})
```

Its manifest then has `"output": "p"`.
Test it on a dataset before simulating. This opens the model as the simulator does, so format errors show up here:

```bash
cd ml
lightpath-clf evaluate --model models/external/<name> --data dataset/<RUN_ID>/omnet_dataset.csv
```

Then pass it to the simulator, from the repository root:

```bash
ons infer --topology TestML --demands 001 --model ml/models/external/<name>
```

## Tests

```bash
pytest ml/tests
```

They need no simulator run: `tests/conftest.py` builds a synthetic dataset in a temporary `LIGHTPATH_CLF_HOME`.
