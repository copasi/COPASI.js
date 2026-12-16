#ifndef COPASIJS_H
#define COPASIJS_H

#include <copasi/CopasiTypes.h>
#include <copasi/utilities/CVersion.h>
#include <copasi/utilities/CCopasiException.h>
#include <copasi/report/CDataHandler.h>

#include "json.hpp"

#include <sstream>

class CExperiment;

/// @brief returns the version of the COPASI library
std::string getVersion();

/// @brief returns all messages from the COPASI library and removes them
///
/// Errors of a failed operation stay readable here until read or cleared,
/// also when the operation returned them already. getModelInfo() reports
/// pending messages once and removes them.
/// @param start the start index of the messages (default 0)
/// @param filter a filter to apply to the messages (messages containing this string will be skipped)
///        (default "" = no message will be skipped)
/// @return the messages as string
std::string getMessages(int start = 0, const std::string& filter="");

/// @brief sets the selection list
/// @param selectionList the selection list
///
/// The selection list controlls which values are returned by the
/// simulation. 
/// 
/// @see getSelectionList, getSelectionValues
///
void setSelectionList(const std::vector<std::string>& selectionList);

/// @return the current selection list
std::vector<std::string> getSelectionList();

/// @brief resets the selection list to the default values
/// by default floating species concentration, as well as elements with ODEs / assignments 
/// are selected.
void resetSelectionList();

/// @return the current selected values
std::vector<double> getSelectionValues();

/// @brief builds a model info object
/// @return the model info as json object
///
/// The info object will be in the following 
/// format:
///
/// ```json
/// {
///  "species": [
///    {
///      "compartment": "compartment",
///      "concentration": 2.9999959316797846,
///      "id": "",
///      "initial_concentration": 2.9999959316797846,
///      "initial_particle_number": 1.80664e+21,
///      "name": "X",
///      "particle_number": 1.80664e+21,
///      "type": "reactions"
///    },
///    ...
///  ],
///  "compartments": [
///    {
///      "id": "",
///      "name": "compartment",
///      "size": 1.0,
///      "type": "fixed"
///    },
///    ...
///  ],
///  "reactions": [
///    {
///      "id": "",
///      "local_parameters": [
///        {
///          "name": "k1",
///          "value": 1.0
///        }
///      ],
///      "name": "R1",
///      "reversible": false,
///      "scheme": "A -> X"
///    },
///    ...
///  ],
///  "global_parameters": [],
///  "time": 0.0,
///  "model": {
///    "name": "The Brusselator",
///    "notes": ""
///    }
///  "status": "success",
///  "messages": ""
///  }
/// ```
nlohmann::ordered_json buildModelInfo();

/// @brief gets the model info object as string
/// @see buildModelInfo
std::string getModelInfo();

/// @brief applies sparse model changes and returns the updated model info
///
/// The patch uses the same section names as @see buildModelInfo. Omitted
/// sections and omitted attributes are left unchanged. Array items are
/// identified by `id` (SBML id) if present and non-empty, otherwise by
/// `name`. Missing array items are not deleted.
///
/// Each element may include `"op": "update"` (default), `"create"`, or
/// `"delete"`. Rename with `new_name` / `new_id` so identity fields stay
/// lookup keys. Create requires `name` (plus `compartment` for species and
/// `scheme` for reactions).
///
/// ```json
/// {
///   "model": { "name": "Renamed" },
///   "species": [
///     { "name": "X", "initial_concentration": 2.0 },
///     { "op": "create", "name": "Z", "compartment": "compartment", "initial_concentration": 1 },
///     { "op": "delete", "name": "Y" }
///   ]
/// }
/// ```
///
/// Deletes run before creates, then updates. On success the return value is
/// the same snapshot as @see getModelInfo. On failure `{ "status": "error",
/// "messages": "..." }` is returned and no changes are applied if
/// validation fails.
///
/// The changes define the model anew: values the patch sets become what
/// reset() and resetAll() return to; other values keep their reset values
/// (for species the initial condition, not the end state of a run). The
/// current state is kept, so the next run continues from it, starting from
/// any value the patch changed.
std::string applyModelChanges(const std::string& json);

/// @brief loads a model from a file
/// @param modelFile the file to load
/// @return the model info as string
std::string loadFromFile(const std::string& modelFile);


/// @brief loads a model from a COMBINE archive
/// @param modelFile the file to load
/// @return the model info as string
std::string loadCombineArchive(const std::string& modelFile);

/// @brief loads a model from a string
/// @param modelString the model as string can be sbml or copasi format
/// @return the model info as string
std::string loadModel(const std::string& modelString);

/// @brief loads a model from the bytes of a COMBINE archive
///
/// Writes the bytes to a temporary file, loads it like loadCombineArchive
/// and deletes the file.
/// @param bytes the archive content
/// @return the model info as string
std::string loadCombineArchiveFromBytes(const std::string& bytes);

/// @brief returns the model as file content
///
/// The model is saved in its current state: after a run that can include
/// end values written into initial values; call reset() / resetAll() first
/// to save the loaded values. The options are a JSON object (all optional):
///
/// ```json
/// {
///   "type": "copasi",          // copasi (default), sbml, sedml or combine
///   "level": 3, "version": 1,  // sbml (default L3V1), sedml (default L1V4),
///                              // combine: the SBML file
///   "model_location": "model.xml", // sedml: where the SBML model is
///   "include_copasi": true,    // combine only
///   "include_sbml": true,
///   "include_data": true,      // experiment data files
///   "include_sedml": false,
///   "sedml_level": 1, "sedml_version": 4
/// }
/// ```
///
/// Keys that do not apply to the type and unknown keys are ignored.
/// @param options the options as JSON string; empty for the COPASI format
/// @return the file content (for combine binary zip data); empty on error,
///         with the reason in the messages (getMessages)
std::string saveModel(const std::string& options = "");

/// @brief creates a new empty model
/// @return the model info as string
std::string newModel();

/// @brief resets the transient state
///
/// Species, compartments and global quantities that change during a run go
/// back to their initial values: as loaded or last set by applyModelChanges,
/// by setValue on an initial value (e.g. "[S1]_0") or by updateInitialState().
/// Constants (fixed values, local parameters) keep their current values.
void reset();

/// @brief resets the model completely
///
/// Like reset(), and constants go back too: the model returns to its state
/// after loading or after the last applyModelChanges, undoing all setValue
/// changes since.
void resetAll();

/// @brief makes the current state the initial state
///
/// Copies the current values of species, compartments and global quantities
/// into their initial values (like COPASI's "update initial state from
/// current state"). The model's initial time is kept. reset() returns to the
/// new initial state afterwards; resetAll() still returns to the model as
/// loaded or last changed by applyModelChanges.
void updateInitialState();

/// @brief makes the initial state the current state
///
/// Copies the initial values into the current values; the opposite of
/// updateInitialState(). Unlike reset(), it uses the model's initial values
/// as they are now (a run with "update model" writes its end state there).
void applyInitialState();


/// @brief applies a yaml string to the model
/// @param yaml the yaml string to apply
///
///
/// The problem / method options as returned by @see getTimeCourseSettings
/// To change initial condictions you would use:
///
/// ```json
/// {
///  "initial_values":
///    {
///      "name": value,
///      ...
///    }
/// }
/// ```
///
///  where `name` would be the display name of the element to change. If no 
/// specific reference is used, the initial concentration will be changed 
/// for species, and initial values for all other model entities. 
///
/// The syntax to use for specific references would be: `[A]_0` for the initial 
/// concentration of species `A`, `Values[t].InitialValue` for the initial value
/// of a global parameter or `(r1).k` for the local parameter `k` of reaction `r1`.
void applyYaml(nlohmann::ordered_json& yaml);

/// @brief returns the last simulation result from the
/// time series object as 2D double vector
std::vector<std::vector<double>> getSimulationResults2D();

/// @brief number of rows in the last simulation matrix (recorded steps)
size_t getSimulationMatrixRows();

/// @brief number of columns in the last simulation matrix (variables)
size_t getSimulationMatrixCols();

/// @brief last simulation as a row-major flat buffer
///
/// Index is `step * cols + variable`. The vector is filled once from the
/// data handler or time series and reused until the next simulation.
const std::vector<double>& getSimulationMatrixData();

/// @brief runs the steady state task and returns the 
/// closeness to steady state as result. 
/// @param stabilityAnalysis if true the stability analysis will be performed
/// @param forceUpdateModel if true the model will be updated with the steady state values
///                         otherwise the task setting will be honored
/// @return the closeness to steady state
double steadyState(bool stabilityAnalysis=true, bool forceUpdateModel=true);

/// @brief returns the steady state status
/// @return the steady state status as string
std::string getSteadyStateStatus();

/// @brief returns the status of the last stability analysis as string
/// @return the status of the last stability analysis as string
std::string getStabilityAnalysis();

/// @brief returns the steady state protocol as string
/// @return the steady state protocol as string
std::string getSteadyStateProtocol();

/// @brief performs metabolic control analysis
///
/// To retrieve the results use the following functions:
/// - @see getFluxControlCoefficients(bool scaled)
/// - @see getConcentrationControlCoefficients(bool scaled)
/// - @see getElasticities(bool scaled)
///
/// @param performSteadyState param indicating, whether the steady state
/// should be computed before the MCA computations
///
/// @return boolean indicating success
bool computeMca(bool performSteadyState=true, bool updateModel=true);

/// @brief returns the MCA protocol as string
/// @return the MCA protocol as string
std::string getMcaProtocol();

/// @brief returns the MCA settings as string
/// @return the MCA settings as string
std::string getMcaSettings();

/// @brief sets the MCA settings from a string
/// @param settings the MCA settings as string
/// @return boolean indicating success
bool setMcaSettings(const std::string& settings);


/// @brief returns the LNA settings as string
/// @return the LNA settings as string
std::string getLNASettings();

/// @brief sets the LNA settings from a string
/// @param settings the LNA settings as string
/// @return boolean indicating success
bool setLNASettings(const std::string& settings);

/// @brief runs the Linear Noise Approximation task
/// @param useInitialValues if true the initial values are used, otherwise the current state is used
/// @return boolean indicating success
bool runLNA(bool useInitialValues=true);

/// @brief returns the status and results of the last LNA run as JSON string
/// @param scaled if true the scaled results are returned
/// @return JSON string with status, covariance_matrix, reduced_covariance_matrix, and reduced_b_matrix
///
/// ```json
/// {
///   "status": "Steady State found.",
///   "covariance_matrix": {
///     "rows": ["X", "Y", ...],
///     "columns": ["X", "Y", ...],
///     "values": [[...], ...]
///   },
///   "reduced_covariance_matrix": { ... },
///   "reduced_b_matrix": { ... }
/// }
/// ```
std::string getLNAResults(bool scaled=true);

/// @brief runs the Lyapunov Exponents task with its current settings
/// @param useInitialValues if true the initial values are used, otherwise the current state is used
/// @return boolean indicating success; on failure getLyapunovResults returns the messages
bool runLyapunov(bool useInitialValues=true);

/// @brief returns the results of the last Lyapunov exponents run as JSON string
///
/// ```json
/// {
///   "status": "success",
///   "exponents": [0.0012, -0.53],
///   "sum": -0.5288,
///   "divergence": -0.529
/// }
/// ```
///
/// `divergence` is present only when it was requested. After a failed run, or
/// before any run: `{ "status": "error", "messages": "..." }`.
std::string getLyapunovResults();

/// @brief returns the conserved moieties (mass conservation relations) of the
/// model as JSON array; no task is run
///
/// ```json
/// [
///   {
///     "dependent_species": "IKKIkBb-NF-kB",
///     "total_amount": 0.1,
///     "total_number": 6.02214076e+16,
///     "unit": "\u00b5mol",
///     "expression": "IKKIkBb-NF-kB + NF-kB + NF-kBn + ..."
///   }
/// ]
/// ```
///
/// The totals use the current initial values; `total_amount` is in the
/// model's quantity unit, `total_number` in particles.
std::string getMoieties();

/// @brief runs the Elementary Flux Modes task and returns the modes as json string
///
/// ```json
/// [
///   {
///     "index": 0,
///     "reaction_name": ["1 * R3", "1 * R2"],
///     "reversible": false,
///     "net_reaction": "B -> D",
///     "internal_species": "Y, X",
///     "reactions": [{ "name": "R3", "coefficient": 1 }, { "name": "R2", "coefficient": 1 }]
///   }
/// ]
/// ```
///
/// An elementary flux mode is a minimal set of reactions that can carry a
/// steady-state flux. `reaction_name` prints coefficients rounded to
/// integers; `reactions` has the exact values. On error the array is empty
/// and the reason is in getMessages().
std::string getElementaryFluxModes();

/// @brief returns the settings of the sensitivities task as json string
///
/// ```json
/// {
///   "update_model": false,
///   "scheduled": false,
///   "method": { "Delta factor": 0.001, "Delta minimum": 1e-12, "name": "Sensitivities Method" },
///   "sub_task": "Steady State",
///   "effect": "Non-Constant Concentrations of Species",
///   "cause": "All Parameter Values",
///   "secondary_cause": "Not Set"
/// }
/// ```
///
/// `sub_task` is one of Evaluation, Steady State, Time Series, Parameter
/// Estimation, Optimization, Cross Section. Effects and causes are object
/// list names, or the display name of a single object.
std::string getSensitivitySettings();

/// @brief changes the sensitivities task from json in the format of getSensitivitySettings
///
/// Only the keys given change. `sub_task` also accepts "Steady-State" and
/// "Time-Course". Effects and causes may be object list names, CNs or
/// display names; lists the subtask does not offer (see
/// getSensitivityOptions) are rejected, and the effect cannot be "Not Set".
/// "Not Set" as secondary cause removes it. On failure nothing changes.
/// @return true if successful; on failure the reason is in the messages
bool setSensitivitySettings(const std::string& json);

/// @brief returns the names setSensitivitySettings accepts for a sub_task
///
/// ```json
/// { "sub_task": "Steady State",
///   "sub_tasks": ["Evaluation", "Steady State", ...],
///   "effects": ["Single Object", "All Variables of the model", ...],
///   "causes": ["Not Set", "Single Object", "Local Parameter Values", ...] }
/// ```
///
/// The lists are COPASI's, in COPASI's order. "Single Object" stands for a
/// single object given by CN or display name. secondary_cause accepts the
/// names of causes.
/// @param subTask the sub_task (as in setSensitivitySettings); empty for the
///        current one
/// @return the options; "{}" for an unknown sub_task (reason in the messages)
std::string getSensitivityOptions(const std::string& subTask = "");

/// @brief runs the sensitivities task with its current settings
/// @return true on success; on failure getSensitivityResults returns the messages
bool runSensitivities(bool useInitialValues = true);

/// @brief returns the results of the last sensitivities run as json string
///
/// ```json
/// {
///   "status": "success",
///   "scaled": {
///     "dimensions": [
///       { "description": "Target functions, ...", "names": ["[X]", "[Y]"] },
///       { "description": "Variables 1, ...", "names": ["(R1).k1", "(R4).k1"] }
///     ],
///     "values": [[1, -1], [-1, 1]]
///   },
///   "unscaled": { ... },
///   "summarized": { ... }
/// }
/// ```
///
/// One dimension per effect / cause / secondary cause with more than one
/// element, in that order; `values` is nested once per dimension (a number
/// for none). `summarized` (the 2-norm over the effects) only when the
/// effect is a list. Errors: `{"status": "error", "messages": "..."}`
/// ("no results" before a run).
std::string getSensitivityResults();

/// @brief returns the settings of the parameter scan task as json string
///
/// ```json
/// {
///   "update_model": false,
///   "scheduled": false,
///   "subtask": "Steady-State",
///   "output_during_subtask": false,
///   "output_specification": [],
///   "continue_from_current_state": false,
///   "continue_on_error": false,
///   "scan_items": [
///     { "type": "scan", "num_steps": 8, "log": true, "min": 0.01, "max": 100,
///       "values": [], "use_values": false,
///       "item": "Values[k].InitialValue", "cn": "CN=Root,..." },
///     { "type": "repeat", "num_steps": 500 },
///     { "type": "random", "num_steps": 0, "log": false, "min": 0.1, "max": 0.4,
///       "distribution": "uniform", "item": "[S]_0", "cn": "CN=Root,..." },
///     { "type": "parameter_set", "num_steps": 2, "parameter_sets": ["a", "b"] }
///   ]
/// }
/// ```
///
/// Items are nested: for each value of the first item, all values of the
/// next are processed; the subtask runs at every point. For random items
/// min/max are: uniform lower/upper bound, normal mean/standard deviation,
/// poisson mean (max unused), gamma shape/scale. Break items are left out.
std::string getScanSettings();

/// @brief changes the parameter scan task from json in the format of getScanSettings
///
/// Only the keys given change; `scan_items` replaces all items. An item's
/// object is given by its display name (`item`, or `name`) or, when that
/// does not resolve, by its CN (`cn`, or `object_cn`); a model entity such as
/// `Values[k]` means its initial value. Giving `values` turns `use_values`
/// on. A changed subtask without `output_specification` gets COPASI's
/// default output: During for Time-Course and Cross Section, none for the
/// others. Everything is checked first: on failure nothing changes.
/// @return true if successful; on failure the reason is in the messages
bool setScanSettings(const std::string& json);

/// @brief returns the scan items as json array (see getScanSettings)
std::string getScanItems();

/// @brief replaces the scan items with the json array given (see setScanSettings)
bool setScanItems(const std::string& json);

/// @brief appends one scan item given as json object (see setScanSettings)
bool addScanItem(const std::string& json);

/// @brief runs the parameter scan task and returns the recorded values as json string
///
/// @param output json array of names to record (display names, CNs, or the
///        names the selection list accepts); empty or "null" records the
///        current selection list
///
/// ```json
/// {
///   "status": "success",
///   "num_variables": 2,
///   "recorded_steps": 3,
///   "titles": ["[A]_0", "[X]"],
///   "run_starts": [0],
///   "columns": [[0.5, 1, 2], [0.5, 1, 2]]
/// }
/// ```
///
/// Without subtask output there is one row per successful subtask run;
/// with subtask output (output_specification) the rows the subtask writes
/// before, during and after each run. `run_starts` lists the row where each
/// block starts: a new block begins where COPASI separates output (after
/// each subtask run that writes output, otherwise after each step of an
/// outer item). Errors: `{"status": "error", "messages": "..."}`.
std::string runScan(const std::string& output);

/// @brief runs the Optimization task
/// @param useInitialValues if true the initial values are used, otherwise the current state is used
/// @return boolean indicating success
bool runOptimization(bool useInitialValues=true);


/// @brief  returns the names of the optimization items as JSON string
/// @return JSON array with the names of the optimization items
std::string getOptItems();

/// @brief sets the optimization items from a JSON string
/// @param json the JSON string with the optimization items
/// @return boolean indicating success
bool setOptItems(const std::string& json);


/// @brief  returns the names of the optimization constraints as JSON string
/// @return JSON array with the names of the optimization constraints
std::string getOptConstraints();

/// @brief sets the optimization constraints from a JSON string
/// @param json the JSON string with the optimization constraints
/// @return boolean indicating success
bool setOptConstraints(const std::string& json);


/// @brief returns the solution found for the optimization parameters as JSON string
/// @return JSON array with name, lower, upper, and sol for each parameter
///
/// ```json
/// [
///   {
///     "name": "Values[x1]",
///     "lower": -6.0,
///     "upper": 6.0,
///     "sol": 3.0
///   },
///   ...
/// ]
/// ```
std::string getOptSolution();

/// @brief returns information about the last optimization run as JSON string
/// @return JSON object with the statistic
///
/// ```json
/// {
///   "obj": 0.0,
///   "f_evals": 42,
///   "failed_evals_exception": 0,
///   "failed_evals_nan": 0,
///   "constraint_evals": 0,
///   "failed_constraint_evals": 0,
///   "cpu_time": 0.01,
///   "evals_per_sec": 4200.0
/// }
/// ```
std::string getOptStatistic();

/// @brief runs the Parameter Estimation task
/// @param useInitialValues if true the initial values are used, otherwise the current state is used
/// @return boolean indicating success
bool runParameterEstimation(bool useInitialValues=true);

/// @brief returns the solution found for the fit parameters as JSON string
/// @return JSON array with name, lower, upper, sol, and affected for each parameter
///
/// ```json
/// [
///   {
///     "name": "(R1).k2",
///     "lower": 1e-6,
///     "upper": 1e6,
///     "sol": 4.0,
///     "affected": []
///   },
///   ...
/// ]
/// ```
std::string getFitSolution();

/// @brief returns information about the last parameter estimation run as JSON string
/// @return JSON object with the fit statistic
///
/// ```json
/// {
///   "obj": 0.0,
///   "rms": 0.0,
///   "sd": 0.0,
///   "f_evals": 42,
///   "failed_evals_exception": 0,
///   "failed_evals_nan": 0,
///   "constraint_evals": 0,
///   "failed_constraint_evals": 0,
///   "cpu_time": 0.01,
///   "evals_per_sec": 4200.0,
///   "data_points": 100,
///   "valid_data_points": 100
/// }
/// ```
std::string getFitStatistic();


/// @brief returns the correlation matrix of the last parameter estimation run as JSON string
/// @return JSON object with the correlation matrix
std::string getCorrelationMatrix();

/// @brief returns the FIM of the last parameter estimation run as JSON string
/// 
/// This also includes the FIM eigenvalues and eigenvectors
/// 
/// @return JSON object with the FIM, eigenvalues, and eigenvectors both scaled and unscaled
std::string getFim();


/// @brief returns the names of the fit items as JSON string
/// @return JSON array with the names of the fit items
std::string getFitItems();

/// @brief sets the fit items from a JSON string
/// @param json the JSON string with the fit items
/// @return boolean indicating success
bool setFitItems(const std::string& json);

/// @brief returns the names of the fit constraints as JSON string
/// @return JSON array with the names of the fit constraints
std::string getFitConstraints();

/// @brief sets the fit constraints from a JSON string
/// @param json the JSON string with the fit constraints
/// @return boolean indicating success
bool setFitConstraints(const std::string& json);

/// @brief runs a simulation and returns the result as json string
/// @param yaml the yaml string with the simulation settings and possibly 
/// changed initial values the format is the same as @see applyYaml
/// @return the result as json string in the following format
///
/// ```json
/// {
///     "num_variables": 3,
///     "recorded_steps": 11,
///     "titles": [
///       "Time",
///       ...
///     ],
///     "columns": [
///       [
///         0.0,
///         1.0,
///         ...
///       ],
///       ...
///     ]
/// }
/// ```
///
/// @param includeData when false, `columns` is omitted from the JSON
std::string simulateYaml(const std::string& processingYaml, bool includeData = true);

/// @brief runs a simulation and returns the result as json string
///
/// This function uses the current model state and the current time course settings
/// @see getTimeCourseSettings
///
/// @return the result as json string in the following format
///
/// ```json
/// {
///     "num_variables": 3,
///     "recorded_steps": 11,
///     "titles": [
///       "Time",
///       ...
///     ],
///     "columns": [
///       [
///         0.0,
///         1.0,
///         ...
///       ],
///       ...
///     ]
/// }
/// ```
///
/// @param includeData when false, `columns` is omitted from the JSON
std::string simulate(bool includeData = true);

/// @brief runs a simulation and returns the result as json string
/// @param timeStart the start time of the simulation
/// @param timeEnd the end time of the simulation
/// @param numPoints the number of points to calculate
/// @return the result as json string in the following format
///
/// ```json
/// {
///     "num_variables": 3,
///     "recorded_steps": 11,
///     "titles": [
///       "Time",
///       ...
///     ],
///     "columns": [
///       [
///         0.0,
///         1.0,
///         ...
///       ],
///       ...
///     ]
/// }
/// ```
///
/// @param includeData when false, `columns` is omitted from the JSON
std::string simulateEx(double timeStart, double timeEnd, int numPoints, bool includeData = true);

/// @brief returns the last simulation result from the time course task
// time series object as json string
/// @return the result as json string in the following format
///
/// ```json
/// {
///     "num_variables": 3,
///     "recorded_steps": 11,
///     "titles": [
///       "Time",
///       ...
///     ],
///     "columns": [
///       [
///         0.0,
///         1.0,
///         ...
///       ],
///       ...
///     ]
/// }
/// ```
std::string getSimulationResults();

/// @brief runs a simulation for one outputstep
///
/// This is just a convenience function equivalent of running 
/// simulateEx(startTime, startTime + stepSize, 1)
///
/// @return the end time of the simulation
double oneStep(double startTime, double stepSize);

/// @brief returns the time course settings as json string
/// @return the json string with the following format
///
/// ```json
/// {
/// "problem": {
///   "AutomaticStepSize": false,
///   "StepNumber": 200,
///   "StepSize": 0.5,
///   "Duration": 100.0,
///   "TimeSeriesRequested": true,
///   "OutputStartTime": 2.0,
///   "Output Event": false,
///   "Start in Steady State": false,
///   "Use Values": false,
///   "Values": "",
///   "Continue on Simultaneous Events": false
/// },
/// "method": {
///   "Integrate Reduced Model": true,
///   "Relative Tolerance": 1e-06,
///   "Absolute Tolerance": 1e-12,
///   "Max Internal Steps": 10000,
///   "Max Internal Step Size": 0.0,
///   "name": "Deterministic (LSODA)"
/// }
/// ```
///
std::string getTimeCourseSettings();

/// @brief sets the time course settings from a json string
/// @param settings the json string with the same format as @see getTimeCourseSettings
void setTimeCourseSettings(const std::string& settings);

/// @return the name of all reactions in the model
std::vector<std::string> getReactionNames();

/// @return the sbml ids of all reactions if defined
std::vector<std::string> getReactionIds();

/// @return the reaction rates
std::vector<double> getReactionRates();

/// @return the names of all floating species
std::vector<std::string> getFloatingSpeciesNames();

/// @return the sbml ids of all floating species if defined
std::vector<std::string> getFloatingSpeciesIds();

/// @return the concentrations of all floating species
std::vector<double> getFloatingSpeciesConcentrations();

/// @return the rates of change of all floating species
std::vector<double> getRatesOfChange();

/// @return the names of all boundary species
std::vector<std::string> getBoundarySpeciesNames();

/// @return the sbml ids of all boundary species if defined
std::vector<std::string> getBoundarySpeciesIds();

/// @return the concentrations of all boundary species
std::vector<double> getBoundarySpeciesConcentrations();

/// @return the names of all compartments
std::vector<std::string> getCompartmentNames();

/// @return the sbml ids of all compartments if defined
std::vector<std::string> getCompartmentIds();

/// @return the sizes of all compartments
std::vector<double> getCompartmentSizes();

/// @return the names of all global parameters
std::vector<std::string> getGlobalParameterNames();

/// @return the the sbml ids of all global parameters if defined
std::vector<std::string> getGlobalParameterIds();

/// @return the values of all global parameters
std::vector<double> getGlobalParameterValues();

/// @brief returns local paramters names
/// 
/// The local parameter names will be (reaction name).(local parameter name)
/// 
/// @return the names of all local parameters
std::vector<std::string> getLocalParameterNames();

/// @return local paramters values
std::vector<double> getLocalParameterValues();

/// @return the value of the selected symbol (lookup via name or sbml id)
/// @param nameOrId the symbol to look up (name or sbml id)
double getValue(const std::string& nameOrId);

/// @brief sets the value of the selected symbol
///
/// With a name or SBML id (e.g. "S1") the current value is set and the next
/// run starts from it; reset() undoes it for species and other values that
/// change during a run, resetAll() for constants. With an initial value
/// (e.g. "[S1]_0") the initial condition is set, which reset() keeps and
/// resetAll() undoes.
/// @param nameOrId the symbol to set (name or sbml id)
/// @param value the value to set
void setValue(const std::string& nameOrId, double value);

/// sets the value by display name
void setValueByName(const std::string& name, double value);

/// @brief returns the Jacobian at steady state as JSON string
/// @return the Jacobian as JSON string in the following format
///
/// ```json
/// {
///     "rows": ["X", "Y", ...],
///     "columns": ["X", "Y", ...],
///     "values": [
///         [1.0, 0.0, ...],
///         [0.0, 1.0, ...],
///         ...
///     ]
/// }
/// ```
std::string getJacobian();

/// @brief returns the Jacobian at steady state as 2D double vector
std::vector<std::vector<double>> getJacobian2D();

/// @brief returns the eigenvalues of the Jacobian at steady state as 2D double vector
std::vector<std::vector<double>> getEigenValues2D();

/// @brief returns the reduced Jacobian at steady state as JSON string
/// @return the Jacobian as JSON string in the following format
///
/// ```json
/// {
///     "rows": ["X", "Y", ...],
///     "columns": ["X", "Y", ...],
///     "values": [
///         [1.0, 0.0, ...],
///         [0.0, 1.0, ...],
///         ...
///     ]
/// }
/// ```
std::string getJacobianReduced();


/// @brief returns the stoichiometry matrix as JSON string
/// @param reduced if true the reduced stoichiometry matrix is returned, otherwise the full matrix is returned
/// @return the matrix as JSON string in the following format
///
/// ```json
/// {
///     "rows": ["X", "Y", ...],
///     "columns": ["X", "Y", ...],
///     "values": [
///         [1.0, 0.0, ...],
///         [0.0, 1.0, ...],
///         ...
///     ]
/// }
/// ```
std::string getStoichiometryMatrix(bool reduced = false);

/// @brief returns the link matrix as JSON string
/// @return the link matrix as JSON string in the following format
///
/// ```json
/// {
///     "rows": ["X", "Y", ...],
///     "columns": ["X", "Y", ...],
///     "values": [
///         [1.0, 0.0, ...],
///         [0.0, 1.0, ...],
///         ...
///     ]
/// }
/// ```
std::string getLinkMatrix();

/// @brief returns the reduced Jacobian at steady state as 2D double vector
std::vector<std::vector<double>> getJacobianReduced2D();

/// @brief returns the reduced eigenvalues of the Jacobian at steady state as 2D double vector
std::vector<std::vector<double>> getEigenValuesReduced2D();

/// @brief returns the flux control coefficients as JSON string
/// @param scaled if true the scaled coefficients are returned
std::string getFluxControlCoefficients(bool scaled);

/// @brief returns the flux control coefficients as 2D double vector
/// @param scaled if true the scaled coefficients are returned
std::vector<std::vector<double>> getFluxControlCoefficients2D(bool scaled);

/// @brief returns the concentration control coefficients as JSON string
/// @param scaled if true the scaled coefficients are returned
std::string getConcentrationControlCoefficients(bool scaled);

/// @brief returns the concentration control coefficients as 2D double vector
/// @param scaled if true the scaled coefficients are returned
std::vector<std::vector<double>> getConcentrationControlCoefficients2D(bool scaled);

/// @brief returns the elasticities as JSON string
/// @param scaled if true the scaled elasticities are returned
std::string getElasticities(bool scaled);

/// @brief returns the elasticities as 2D double vector
/// @param scaled if true the scaled elasticities are returned
std::vector<std::vector<double>> getElasticities2D(bool scaled);

/// @brief returns the last recorded messages from the COPASI library
/// @return the last recorded messages as a string
std::string getLastMessages();

/// @brief clears the last recorded messages from the COPASI library
void clearMessages();

/// @brief returns the auto update model setting
/// @return true if the model is update flag is forced to true, false if the tasks setting is honored.
bool getAutoUpdateModel();

/// @brief sets the auto update model setting
/// @param autoUpdate if true the model is update flag is forced to true, if false the tasks setting is honored.
/// 
void setAutoUpdateModel(bool autoUpdate);

/// @brief returns the settings for the optimization task as json string
/// 
/// Additionally to the settings returned by getTaskSettings, this
/// method returns the objective function, subtask, optimization items
/// and constraints.
///
/// @return  the settings for the optimization task as json string
std::string getOptSettings();

/// @brief sets the optimization task from json in the format of getOptSettings
///
/// Only the keys present are changed; "items" and "constraints" replace the
/// lists. The objective may use display names in braces
/// ("{Values[k].InitialValue}", "{TaskList[Linear Noise Approximation].Covariance matrix[P][P]}"),
/// CNs in angle brackets ("<CN=Root,...>") or both. Everything is checked
/// before anything changes.
///
/// @param json the settings as json string
/// @return true on success; on failure the reason is in the messages
bool setOptSettings(const std::string& json);

/// @brief returns the settings for the parameter estimation task as json string
///
/// Additionally to the settings returned by getTaskSettings, this
/// method returns the fit items, constraints and data filenames.
///
/// @return  the settings for the parameter estimation task as json string
std::string getFitSettings();

/// @brief returns the names of all experiments
/// @return the names of all experiments
std::vector<std::string> getExperimentNames();

/// @brief returns the experiment with the given name
/// @param experimentName the name of the experiment to get
/// @return the experiment as json object
///
/// ```json
/// {
///     "name": "Experiment 1",
///     "filename": "data.csv",
///     "type": "Time-Course" | "SteadyState"
///     "separator": "\t",
///     "first_row": "1",
///     "last_row": "10",
///     "weight_method": "Mean" | "Mean Square" | "Standard Deviation" | "Value Scaling",
///     "normalize_per_experiment": "false",
///     "mapping": [{'column': 0,
///         'type': 'independent',
///         'cn': 'CN=Root,Model=Kinetics of a  Michaelian enzyme measured spectrophotometrically,Vector=Compartments[compartment],Vector=Metabolites[S],Reference=InitialConcentration',
///         'object': '[S]_0'},
///        {'column': 1, 'type': 'time'},
///        {'column': 2,
///         'type': 'dependent',
///         'cn': 'CN=Root,Model=Kinetics of a  Michaelian enzyme measured spectrophotometrically,Vector=Values[signal],Reference=Value',
///         'object': 'Values[signal]'}]}]
/// }
/// ```
nlohmann::ordered_json _getExperimentDefinition(const std::string& experimentName);

/// @brief returns the definition of an experiment as json string
/// @param experimentName the name of the experiment to get the definition for
/// @return the definition of the experiment as json string
std::string getExperimentDefinition(const std::string& experimentName);

/// @brief returns the definitions of all experiments as json string
/// @return the definitions of all experiments as json string
std::string getExperimentDefinitions();

/// @brief returns the data of an experiment
/// @param experimentName the name of the experiment to get the data for
/// @param includeIndependent if true the independent columns are included in the data, otherwise only the dependent columns are returned
/// 
/// The array will contain all rows of the experimental data, each row containing
/// time (if defined), the dependent columns and then the independent columns
/// 
/// @return the data of the experiment as a 2D double vector
std::vector<std::vector<double>> getExperimentData(const std::string& experimentName, bool includeIndependent=true);

/// @brief sets the data of an experiment
/// @param experimentName the name of the experiment to set the data for
/// @param fileName the name of the file to set the data for (will be overwritten)
/// @param data the data to set for the experiment
/// @return true if successful
bool setExperimentData(const std::string& experimentName, 
    const std::string& fileName, 
    const std::vector<std::vector<double>>& data);

/// @brief sets the filename of an experiment
/// @param experimentName the name of the experiment to set the filename for
/// @param fileName the name of the file to set the filename for (has to exist!)
/// @return true if the experiment data could be read from the file; false
/// for an unknown experiment, a missing file, or data that cannot be read
/// (the file name is set in that case). Reading covers all experiments of
/// the set, so a broken experiment elsewhere in the set also gives false.
bool setExperimentFilename(const std::string& experimentName, const std::string& fileName);

/// @brief sets the definition of an experiment from a json string
/// @param experimentName the name of the experiment to set the definition for
/// @param definition the definition as json string
/// @return true if the experiment data could be read with the new
/// definition; false for an unknown experiment or an invalid definition
/// (nothing set), or for data that cannot be read (the definition is set,
/// e.g. rows that are not in the current file). Reading covers all
/// experiments of the set.
bool setExperimentDefinition(const std::string& experimentName, const std::string& definition);

// Validation experiments (the cross validation set of the parameter
// estimation): the same functions as for the experiments above, with the same
// arguments and formats.

/// @brief returns the names of all validation experiments
std::vector<std::string> getValidationNames();

/// @brief returns the definition of a validation experiment as json string
///
/// Same format as getExperimentDefinition, plus "weight" and "threshold" of
/// the validation set (the same in every validation definition).
std::string getValidationDefinition(const std::string& experimentName);

/// @brief returns the definitions of all validation experiments as json string
std::string getValidationDefinitions();

/// @brief returns the data of a validation experiment (see getExperimentData)
std::vector<std::vector<double>> getValidationData(const std::string& experimentName, bool includeIndependent=true);

/// @brief sets the data of a validation experiment (see setExperimentData)
bool setValidationData(const std::string& experimentName,
    const std::string& fileName,
    const std::vector<std::vector<double>>& data);

/// @brief sets the filename of a validation experiment (has to exist)
bool setValidationFilename(const std::string& experimentName, const std::string& fileName);

/// @brief sets the definition of a validation experiment from a json string
///
/// Same format as setExperimentDefinition; the optional keys "weight" and
/// "threshold" change the settings of the validation set.
bool setValidationDefinition(const std::string& experimentName, const std::string& definition);

/// @brief returns the settings of the validation set as json string:
/// `{"weight": 1, "threshold": 5}` (empty object without a fit problem)
std::string getValidationSettings();

/// @brief sets the settings of the validation set from a json string with
/// the optional keys "weight" (0 to 1) and "threshold" (unsigned integer)
/// @return true if successful
bool setValidationSettings(const std::string& settings);

/// @brief applies the current parameter estimation values to the model
///
/// Uses the Statistics method of the Parameter Estimation task so that
/// subsequent experiment simulations use the current parameter values.
///
/// @return true if successful
bool computeCurrentFitSolution();

/// @brief simulates a time-course experiment with the current model state
/// @param experimentName the name of the experiment to simulate
/// @return JSON with name, type, exp_data, dependent_cn, and simulated_data
std::string computeFitTrajectory(const std::string& experimentName);

/// @brief computes a steady-state for the given experiment
/// @param experimentName the name of the experiment to simulate
/// @return JSON with name, type, exp_data, dependent_cn, and simulated_data
std::string computeFitSteadyState(const std::string& experimentName);

/// @brief returns the current fit as json string
/// @param computeCurrentSolution if true the current solution is computed
/// 
/// This function computes the fit of each experiment against the model 
///
/// @return the current fit as json array; empty array if no solution is
/// available (computeCurrentSolution is false and there was no fit or
/// computeCurrentFitSolution yet, or computing the solution failed)
std::string getCurrentFit(bool computeCurrentSolution=true);

/// @brief simulates a time-course validation experiment (see computeFitTrajectory)
std::string computeValidationTrajectory(const std::string& experimentName);

/// @brief computes a steady-state for a validation experiment (see computeFitSteadyState)
std::string computeValidationSteadyState(const std::string& experimentName);

/// @brief returns the current fit of each validation experiment (see getCurrentFit)
std::string getCurrentValidationFit(bool computeCurrentSolution=true);

/// @brief returns the settings of a task as json string
///
/// For Optimization, Metabolic Control Analysis, Linear Noise
/// Approximation, Scan and Sensitivities this is the output of
/// getOptSettings, getMcaSettings, getLNASettings, getScanSettings and
/// getSensitivitySettings.
/// @param taskName the name of the task to get
/// @return the settings of the task as json string
std::string getTaskSettings(const std::string& taskName);

/// @brief sets the settings of a task from a json string
///
/// Optimization, Metabolic Control Analysis, Linear Noise Approximation,
/// Scan and Sensitivities are set with setOptSettings, setMcaSettings,
/// setLNASettings, setScanSettings and setSensitivitySettings. A method
/// name that is not valid for the task fails the call without changes.
/// @param taskName the name of the task to set
/// @param settings the settings as json string
/// @return true if successful; on failure the reason is in the messages
bool setTaskSettings(const std::string& taskName, const std::string& settings);

/// @brief returns the names of all available methods for a task
/// @param taskName the name of the task to get the methods for
/// @return the names of all available methods for the task
std::vector<std::string> getAvailableMethods(const std::string& taskName);

/// @brief sets the method of a task
/// @param taskName the name of the task to set the method for
/// @param methodName the name of the method to set @see getAvailableMethods for available methods
/// @return true if successful; an unknown task or a method that is not valid
///         for the task changes nothing, the reason is in the messages
bool setMethod(const std::string& taskName, const std::string& methodName);

/// @brief runs the named task and returns true if successful
/// @param taskName the name of the task to run
/// @param useInitialValues if true the initial values are used, otherwise the current state is used
/// @return true if the task was run successfully
bool runTask(const std::string& taskName, bool useInitialValues=true);

/// @brief converts all reactions in the model to irreversible reactions
/// @return the new model structure if successful, otherwise the error messages encountered
std::string convertToIrreversible();

#pragma region  // internal calls Internal

/// @brief frees a pointer allocated by the COPASI library
void cpsFree(char *ptr);

/// @brief initializes the COPASI library 
///
/// This function also ensures that a data model exists
///
/// @return 0 if successful, -1 otherwise
int initCps();

/// @brief destroys the API, datamodel and root container
/// calls @see clearLists to clear the lists of objects
void destroyAPI();

void clearLists();

/// @brief ensures that a data model exists
/// This will call @see initCps if necessary
void ensureModel();


/// @brief sets the indentation level for the json output
/// @param indent the indentation level to set
/// 
/// Indentation is expensive, so while the default (2) is 
/// good for human readability, it is not necessary for 
/// machine readability. Set a value of -1 to disable 
/// indentation and save time.
/// 
void setIndent(int indent);

/// @brief returns the current indentation level for the json output
/// @return the current indentation level for the json output
int getIndent();

/// @brief sets what compartment size, quantity unit and Avogadro changes
/// preserve for species
///
/// "concentration" (default): species keep their concentrations, and their
/// particle numbers change; "particle_number": the other way round. Applies
/// to applyModelChanges, setValue on a compartment and the values reset() /
/// resetAll() return to. One setting for the module; it survives model loads.
/// @param value "concentration" or "particle_number"
/// @return false for any other value (the setting is unchanged)
bool setPreserve(const std::string& value);

/// @brief returns what volume and unit changes preserve (see setPreserve)
std::string getPreserve();


/// @brief this function converts a parameter group to a json object
/// @param pGroup the parameter group to convert
/// @param basicOnly if true (default) only the basic information is converted
/// @return an ordered json object
nlohmann::ordered_json convertGroupToJson(CCopasiParameterGroup* pGroup, bool basicOnly = true);

/// @brief this function sets a parameter group from a json object
/// @param pGroup the parameter group to change
/// @param settings the json object with values to change
void setGroupFromJson(CCopasiParameterGroup* pGroup, nlohmann::ordered_json& settings);

bool setOptItemFromJson(CCopasiParameterGroup* pGroup, nlohmann::ordered_json& settings);

/// @brief converts a data handler to a json object
/// @param includeData when false, numeric columns are omitted
nlohmann::ordered_json convertDataHandlerToJSON(const CDataHandler& dh, bool includeData = true);

/// @brief converts a time series to a json object
/// @param includeData when false, numeric columns are omitted
nlohmann::ordered_json convertTimeSeriesToJSON(const CTimeSeries& ts, bool includeData = true);

/// @brief fills a stream with the data from a time series
/// This generates Data in the form of a table (might not be needded anymore)
void fillStream(const CTimeSeries &ts, std::stringstream &str);

/// @brief helper method after loading from file / string
/// constructs a parameter set for the initial state, that is 
// used by the reset method to reset the model to the initial state. 
void loadCommon();

/// @brief runs a simulation and returns the result as json string
/// @param yaml the yaml object with the simulation settings and possibly 
/// changed initial values the format is the same as @see applyYaml
/// @return the result as json string in the following format
///
/// ```json
/// {
///     "num_variables": 3,
///     "recorded_steps": 11,
///     "titles": [
///       "Time",
///       ...
///     ],
///     "columns": [
///       [
///         0.0,
///         1.0,
///         ...
///       ],
///       ...
///     ]
/// }
/// ```
///
/// @param includeData when false, `columns` is omitted from the JSON
std::string simulateJSON(nlohmann::ordered_json& yaml, bool includeData = true);

CDataObject* resolveMcaObject(const std::string& item);

std::string expressionToString(const CExpression *expr);
std::string expressionToString(const std::string &infix);

void addItemsToArray(nlohmann::ordered_json &jsonArray, const std::vector<COptItem *> &items, bool includeStart=true);

#pragma endregion


#endif // COPASIJS_H