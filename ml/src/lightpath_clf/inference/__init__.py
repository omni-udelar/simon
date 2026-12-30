"""
Adapters for the inference workflow.

The simulator embeds a Python interpreter and calls these modules in process, through
`MLBridge` (`src/mlbridge/MLBridge.cc`). The contract is two module-level functions:

    load(model_path: str) -> None       once, when the simulation is initialized
    predict(features: dict) -> float    for each candidate the RSA evaluates

`features` has the 9 keys of `lightpath_clf.contract`, and the return value is the
probability of feasibility. The `.ini` chooses the adapter with
`*.controller.mlModuleName`.

⚠️ `MLBridge` turns any exception from `predict()` into `return 0.0`, which means
"infeasible". So an error in the adapter declares everything infeasible, the simulation
ends normally, and the only trace is an `EV_ERROR` that Cmdenv does not print in express
mode. That is why the adapters validate when loading, once and loudly, instead of
failing on each query.
"""
