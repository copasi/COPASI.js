/**
 * @class COPASI
 * 
 * This class wraps all the functions exported from
 * emscripten and provides a more convenient interface.
 */
class COPASI {

    /**
     * Time course method names.
     * @enum {string}
     */
    TC = {
        /** Deterministic (LSODA) */
        LSODA: 'Deterministic (LSODA)',
        /** Deterministic (RADAU5) */
        RADAU5: 'Deterministic (RADAU5)',
        /** Stochastic (Direct method) */
        DIRECT_METHOD: 'Stochastic (Direct method)',
        /** Stochastic (Gibson + Bruck) */
        GIBSON_BRUCK: 'Stochastic (Gibson + Bruck)',
        /** Stochastic (τ-Leap) */
        TAULEAP: 'Stochastic (τ-Leap)',
    };

    /**
     * Task names.
     * @enum {string}
     */
    TaskNames = {
        /** Time-Course */
        TimeCourse: 'Time-Course',
        /** Steady-State */
        SteadyState: 'Steady-State',
        /** Metabolic Control Analysis */
        MetabolicControlAnalysis: 'Metabolic Control Analysis',
        /** Linear Noise Approximation */
        LinearNoiseApproximation: 'Linear Noise Approximation',
        /** Parameter Estimation */
        ParameterEstimation: 'Parameter Estimation',
        /** Optimization */
        Optimization: 'Optimization',
        /** Lyapunov Exponents */
        LyapunovExponents: 'Lyapunov Exponents',
        /** Parameter Scan */
        Scan: 'Scan',
        /** Elementary Flux Modes */
        ElementaryFluxModes: 'Elementary Flux Modes',
        /** Sensitivities */
        Sensitivities: 'Sensitivities',
    };

    /**
     * Constructs a new COPASI instance from the WASM module
     * @param {object} Module the WASM module
     * 
     */
    constructor(Module) {
        this.Module = Module;

        // init runtime
        this.initCps();
    }

    /**
     * Initializes the COPASI library and ensures that a data model exists.
     *
     * Called automatically by the constructor.
     *
     * @returns {number} 0 if successful, -1 otherwise
     */
    initCps() {
        return this.Module.initCps();
    }

    /**
     * Destroys the API, data model and root container.
     */
    destroy() {
        this.Module.destroy();
    }

    /**
     * Returns the version of the COPASI library.
     *
     * @returns {string} the COPASI version
     */
    getVersion() {
        return this.Module.getVersion();
    }

    /**
     * Returns messages from the COPASI library and removes them.
     *
     * Errors of a failed operation stay readable here until read or cleared,
     * also when the operation already returned them (e.g. in `messages` of
     * its result); for the 2D simulation functions, which return `[]` on
     * failure, this is where the reason is. {@link COPASI#modelInfo}
     * reports pending messages once and removes them.
     *
     * @param {number} [start=0] the start index of the messages
     * @param {string} [filter=""] messages containing this string will be skipped
     *        (default `""` = no message will be skipped)
     * @returns {string} the messages as string
     */
    getMessages(start = 0, filter = "") {
        return this.Module.getMessages(start, filter);
    }

    /**
     * Looks up the value of a model element by name or SBML id.
     *
     * @param {string} nameOrId the symbol to look up (name or SBML id)
     * @returns {number} the value of the selected symbol
     */
    getValue(nameOrId) {
        return this.Module.getModelValue(nameOrId);
    }

    /**
     * Sets the value of a model element by name or SBML id.
     *
     * With a name or SBML id (e.g. `S1`) the current value is set, and the
     * next run starts from it; {@link COPASI#reset} undoes it for species
     * and other values that change during a run, {@link COPASI#resetAll} for
     * constants such as parameters. With an initial value (e.g. `[S1]_0`)
     * the initial condition is set, which `reset` keeps and `resetAll` undoes.
     *
     * @param {string} nameOrId the symbol to set (name or SBML id)
     * @param {number} value the value to set
     */
    setValue(nameOrId, value) {
        this.Module.setModelValue(nameOrId, value);
    }

    /**
     * Resets the model completely.
     *
     * Like {@link COPASI#reset}, and constants such as parameters go back
     * too: the model returns to its state after loading or after the last
     * {@link COPASI#applyModelChanges}, undoing all
     * {@link COPASI#setValue} changes since.
     */
    resetAll() {
        this.Module.resetAll();
    }

    /**
     * Makes the current state the initial state.
     *
     * Copies the current values of species, compartments and global
     * quantities into their initial values; the model's initial time is
     * kept. Afterwards {@link COPASI#reset} returns to this state, while
     * {@link COPASI#resetAll} still returns to the model as loaded or last
     * changed by {@link COPASI#applyModelChanges}.
     */
    updateInitialState() {
        this.Module.updateInitialState();
    }

    /**
     * Makes the initial state the current state: copies the initial values
     * into the current values, the opposite of
     * {@link COPASI#updateInitialState}. Unlike {@link COPASI#reset} it uses
     * the model's initial values as they are now (a run that updates the
     * model writes its end state there).
     */
    applyInitialState() {
        this.Module.applyInitialState();
    }

    /**
     * Advances the model by one step.
     *
     * The step continues from the model's current state, which is labelled
     * with `startTime`, and integrates `stepSize`. It never resets the model
     * and never integrates up to `startTime`: call {@link COPASI#reset} to
     * start again from the initial state. Afterwards the model's time is
     * `startTime + stepSize`. The time course settings are not changed.
     *
     * @example
     * copasi.reset();
     * let t = 0;
     * while (t < 10) t = copasi.oneStep(t, 0.1);
     *
     * @param {number} startTime the time of the current state
     * @param {number} stepSize the length of the step
     * @returns {number} the end time `startTime + stepSize`, or NaN on error
     */
    oneStep(startTime, stepSize) {
        return this.Module.oneStep(startTime, stepSize);
    }

    /**
     * loads an example (if the WASM module was compiled with FS support)
     * 
     * @param {string} path 
     * @returns model information as an object
     */
    loadExample(path) 
    {
        return JSON.parse(this.Module.loadFromFile(path));
    }

    /**
     * Loads a model from a string containing the model in 
     * SBML or COPASI format. 
     * 
     * @param {string} modelCode in SBML or COPASI format
     * @returns model information as an object
     */
    loadModel(modelCode)
    {
        return JSON.parse(this.Module.loadModel(modelCode));
    }

    /**
     * Creates a new empty model.
     *
     * @returns model information as an object
     */
    newModel()
    {
        return JSON.parse(this.Module.newModel());
    }

    /**
     * Loads a model from a COMBINE archive.
     *
     * @param {string|Uint8Array|ArrayBuffer} pathOrBytes the path to the
     *        COMBINE archive (in the module's file system), or its content
     *        (e.g. from saveModel({type: 'combine'}) or a fetch)
     * @returns model information as an object
     */
    loadCombineArchive(pathOrBytes)
    {
        if (typeof pathOrBytes === 'string')
            return JSON.parse(this.Module.loadCombineArchive(pathOrBytes));
        const bytes = pathOrBytes instanceof ArrayBuffer
            ? new Uint8Array(pathOrBytes)
            : pathOrBytes;
        return JSON.parse(this.Module.loadCombineArchiveFromBytes(bytes));
    }

    /**
     * Returns the model as file content, in its current state (after a run
     * this can include end values written into initial values; call reset()
     * or resetAll() first to save the loaded values).
     *
     * @param {object} [options] all optional:
     *   - `type`: 'copasi' (default), 'sbml', 'sedml' or 'combine'
     *   - `level`, `version`: of the type's language (SBML default 3/1,
     *     SED-ML default 1/4); for 'combine' those of the SBML file
     *   - `model_location`: 'sedml' only, where the SBML model is
     *     (default 'model.xml')
     *   - `include_copasi`, `include_sbml`, `include_data` (default true),
     *     `include_sedml` (default false), `sedml_level`, `sedml_version`
     *     (default 1/4): 'combine' only
     * @returns {string|Uint8Array} a string for 'copasi', 'sbml' and 'sedml';
     *          the zip archive as Uint8Array for 'combine'
     * @throws {Error} on invalid options or when the export fails
     */
    saveModel(options = {})
    {
        const result = this.Module.saveModel(JSON.stringify(options ?? {}));
        if (result === null || result === undefined)
            throw new Error(this.Module.getMessages().trim() || 'saveModel failed');
        return result;
    }

    /**
     * simulates the currently loaded model with its current 
     * time course settings.
     * 
     * @param {boolean} [includeData=true] when false, numeric columns are omitted
     * @returns {object} simulation results as object
     */
    simulate(includeData = true) {
        return JSON.parse(this.Module.simulate(includeData));
    }

    /**
     * simulates the currently loaded model with its current 
     * time course settings.
     * 
     * @returns {number[][]} simulation results as 2D array
     */
    simulate2D() {
        this.Module.simulate();
        return this._simulationMatrixToArray();
    }

    /**
     * simulates the currently loaded model from startTime to
     * endTime with numPoints points.
     *
     * The run continues from the model's current state, which is labelled
     * with `startTime`, and integrates `endTime - startTime`. It never resets
     * the model and never integrates up to `startTime`: call
     * {@link COPASI#reset} first to simulate from the initial state. To skip
     * a transient, use {@link COPASI#simulateYaml} with `OutputStartTime`.
     * (Before 0.1.0 a `startTime` after the initial time integrated silently
     * from the initial time up to `startTime`.)
     *
     * @param {number} startTime the time of the current state
     * @param {number} endTime
     * @param {number} numPoints
     * @param {boolean} [includeData=true] when false, numeric columns are omitted
     * 
     * @returns {object} simulation results as object
     */
    simulateEx(startTime, endTime, numPoints, includeData = true) {
        return JSON.parse(this.Module.simulateEx(startTime, endTime, numPoints, includeData));
    }

    /**
     * simulates the currently loaded model from startTime to
     * endTime with numPoints points, see {@link COPASI#simulateEx}.
     *
     * @param {number} startTime the time of the current state
     * @param {number} endTime
     * @param {number} numPoints
     *
     * @returns {number[][]} simulation results as 2D array
     */
    simulateEx2D(startTime, endTime, numPoints) {
        this.Module.simulateEx(startTime, endTime, numPoints);
        return this._simulationMatrixToArray();
    }

    /**
     * simulates the currently loaded model after applying
     * the processing instructions.
     *
     * The problem / method options are the same as returned by
     * {@link COPASI#timeCourseSettings}. To change initial conditions:
     *
     * ```json
     * {
     *  "initial_values":
     *    {
     *      "name": value,
     *      ...
     *    }
     * }
     * ```
     *
     * If no specific reference is used, the initial concentration will be
     * changed for species, and initial values for all other model entities.
     * Specific references use COPASI display names, e.g. `[A]_0` for the
     * initial concentration of species `A`, `Values[t].InitialValue` for a
     * global parameter, or `(r1).k` for the local parameter `k` of reaction `r1`.
     * 
     * @param {object|string} yamlProcessingOptions
     * @param {boolean} [includeData=true] when false, numeric columns are omitted
     * @returns {object} simulation results as object
     */
    simulateYaml(yamlProcessingOptions, includeData = true) {
        if (typeof yamlProcessingOptions !== 'string') {
            yamlProcessingOptions = JSON.stringify(yamlProcessingOptions);
        }
        return JSON.parse(this.Module.simulateYaml(yamlProcessingOptions, includeData));
    }

    /**
     * simulates the currently loaded model after applying
     * the processing instructions.
     *
     * The processing options are the same as for {@link COPASI#simulateYaml}.
     * 
     * @param {object|string} yamlProcessingOptions
     * @returns {number[][]} simulation results as 2D array
     */
    simulateYaml2D(yamlProcessingOptions) {
        if (typeof yamlProcessingOptions !== 'string') {
            yamlProcessingOptions = JSON.stringify(yamlProcessingOptions);
        }
        this.Module.simulateYaml(yamlProcessingOptions);
        return this._simulationMatrixToArray();
    }

    /**
     * Resets the transient state.
     *
     * Species, compartments and global quantities that change during a run
     * go back to their initial values: as loaded or last set by
     * {@link COPASI#applyModelChanges}, by {@link COPASI#setValue} on an
     * initial value (e.g. `[S1]_0`) or by
     * {@link COPASI#updateInitialState}. Constants such as parameters keep their
     * current values; use {@link COPASI#resetAll} to reset them too.
     */
    reset() {
        this.Module.reset();
    }


    /**
     * Returns the COPASI version.
     *
     * @example
     * var copasi = new COPASI(Module);
     * console.log(copasi.version);
     * // prints something like:
     * // 4.32.284
     * @type {string}
     */
    get version() {
        return this.Module.getVersion();
    }

    /**
     * Whether simulations automatically update the model.
     * @type {boolean}
     */
    get autoUpdateModel() {
        return this.Module.getAutoUpdateModel();
    }

    set autoUpdateModel(value) {
        this.Module.setAutoUpdateModel(value);
    }

    /**
     * Converts a WASM vector to a JavaScript array and frees the vector.
     *
     * Vectors returned by the module are copies on the WASM heap; they are
     * not garbage collected and must be deleted once converted.
     * @private
     * @param {object} v WASM vector (deleted by this call)
     * @returns {Array} the converted array
     */
    _vectorToArray(v) {
        try {
            var n = v.size();
            var result = new Array(n);
            for (var i = 0; i < n; i++) {
                result[i] = v.get(i);
            }
            return result;
        } finally {
            v.delete();
        }
    }

    /**
     * Copies the last simulation into a JavaScript 2D array (one row per
     * time point), reading the flat simulation matrix in one pass. This is
     * much cheaper than converting a nested WASM vector element by element.
     * @private
     * @returns {number[][]} the simulation results
     */
    _simulationMatrixToArray() {
        const m = this.Module.getSimulationMatrix();
        const data = m.data;
        const cols = m.cols;
        const result = new Array(m.rows);
        // copy everything before anything else runs: the data aliases WASM
        // memory. A plain loop is ~15x faster than Array.from per row.
        for (let i = 0; i < m.rows; i++) {
            const row = new Array(cols);
            for (let j = 0; j < cols; j++) {
                row[j] = data[i * cols + j];
            }
            result[i] = row;
        }
        return result;
    }

    /**
     * Converts a WASM 2D vector to a JavaScript 2D array and frees the vector.
     *
     * Each row returned by `get(i)` is a separate copy and is freed as well.
     * @private
     * @param {object} v WASM 2D vector (deleted by this call)
     * @returns {Array[]} the converted 2D array
     */
    _vector2dToArray(v) {
        try {
            var n = v.size();
            var result = new Array(n);
            for (var i = 0; i < n; i++) {
                result[i] = this._vectorToArray(v.get(i));
            }
            return result;
        } finally {
            v.delete();
        }
    }

    /**
     * Returns floating species concentrations.
     * @type {number[]}
     */
    get floatingSpeciesConcentrations() {
        return this._vectorToArray(this.Module.getFloatingSpeciesConcentrations());
    }

    /**
     * Returns rates of change of floating species.
     * @type {number[]}
     */
    get ratesOfChange() {
        return this._vectorToArray(this.Module.getRatesOfChange());
    }

    /**
     * Returns floating species names.
     * @type {string[]}
     */
    get floatingSpeciesNames() {
        return this._vectorToArray(this.Module.getFloatingSpeciesNames());
    }

    /**
     * Returns floating species ids.
     * @type {string[]}
     */
    get floatingSpeciesIds() {
        return this._vectorToArray(this.Module.getFloatingSpeciesIds());
    }

    /**
     * Returns boundary species concentrations.
     * @type {number[]}
     */
    get boundarySpeciesConcentrations() {
        return this._vectorToArray(this.Module.getBoundarySpeciesConcentrations());
    }

    /**
     * Returns boundary species names.
     * @type {string[]}
     */
    get boundarySpeciesNames() {
        return this._vectorToArray(this.Module.getBoundarySpeciesNames());
    }

    /**
     * Returns boundary species ids.
     * @type {string[]}
     */
    get boundarySpeciesIds() {
        return this._vectorToArray(this.Module.getBoundarySpeciesIds());
    }

    /**
     * Returns reaction names.
     * @type {string[]}
     */
    get reactionNames() {
        return this._vectorToArray(this.Module.getReactionNames());
    }
    
    /**
     * Returns reaction ids.
     * @type {string[]}
     */
    get reactionIds() {
        return this._vectorToArray(this.Module.getReactionIds());
    }
    /**
     * Returns reaction rates.
     * @type {number[]}
     */
    get reactionRates() {
        return this._vectorToArray(this.Module.getReactionRates());
    }

    /**
     * Returns compartment names.
     * @type {string[]}
     */
    get compartmentNames() {
        return this._vectorToArray(this.Module.getCompartmentNames());
    }

    /**
     * Returns compartment ids.
     * @type {string[]}
     */
    get compartmentIds() {
        return this._vectorToArray(this.Module.getCompartmentIds());
    }
    /**
     * Returns compartment sizes.
     * @type {number[]}
     */
    get compartmentSizes() {
        return this._vectorToArray(this.Module.getCompartmentSizes());
    }

    /**
     * Returns global parameter names.
     * @type {string[]}
     */
    get globalParameterNames() {
        return this._vectorToArray(this.Module.getGlobalParameterNames());
    }

    /**
     * Returns global parameter ids.
     * @type {string[]}
     */
    get globalParameterIds() {
        return this._vectorToArray(this.Module.getGlobalParameterIds());
    }
    /**
     * Returns global parameter values.
     * @type {number[]}
     */
    get globalParameterValues() {
        return this._vectorToArray(this.Module.getGlobalParameterValues());
    }

    /**
     * Returns local parameter names.
     *
     * Local parameter names, consist of the reaction name in brackets, followed by a dot 
     * and the parameter name. So for example: `(reaction1).k1` for the 
     * local parameter `k1` of the reaction `reaction1`.
     * @type {string[]}
     */
    get localParameterNames() {
        return this._vectorToArray(this.Module.getLocalParameterNames());
    }

    /**
     * Returns local parameter values.
     * @type {number[]}
     */
    get localParameterValues() {
        return this._vectorToArray(this.Module.getLocalParameterValues());
    }

    /**
     * The time course settings as JSON object.
     * @type {object}
     */
    get timeCourseSettings() {
        return JSON.parse(this.Module.getTimeCourseSettings());
    }

    set timeCourseSettings(arg) {
        // test wether arg is string, otherwise stringify
        if (typeof arg !== 'string') {
            arg = JSON.stringify(arg);
        }
        return this.Module.setTimeCourseSettings(arg);
    }


    /**
     * The MCA settings as JSON object.
     * @type {object}
     */
    get mcaSettings() {
        return JSON.parse(this.Module.getMcaSettings());
    }

    set mcaSettings(arg) {
        if (typeof arg !== 'string') {
            arg = JSON.stringify(arg);
        }
        return this.Module.setMcaSettings(arg);
    }


    /**
     * The LNA settings as JSON object.
     * @type {object}
     */
    get lnaSettings() {
        return JSON.parse(this.Module.getLNASettings());
    }

    set lnaSettings(arg) {
        if (typeof arg !== 'string') {
            arg = JSON.stringify(arg);
        }
        return this.Module.setLNASettings(arg);
    }

    /**
     * Model information as object.
     * @type {object}
     */
    get modelInfo() {
        return JSON.parse(this.Module.getModelInfo());
    }

    /**
     * Applies sparse model changes and returns the updated model information.
     *
     * The patch uses the same section names as {@link COPASI#modelInfo}.
     * Omitted sections and omitted attributes are left unchanged. Array
     * items are identified by `id` (SBML id) if present and non-empty,
     * otherwise by `name`. Missing array items are not deleted.
     *
     * Each element may include `op: "update"` (default), `"create"`, or
     * `"delete"`. Rename with `new_name` / `new_id`. Create requires `name`
     * (plus `compartment` for species and `scheme` for reactions).
     *
     * The changes define the model anew: values the patch sets become what
     * {@link COPASI#reset} and {@link COPASI#resetAll} return to; other
     * values keep their reset values. The current state is kept, so the next
     * run continues from it, starting from any value the patch changed.
     *
     * @param {object|string} changes sparse model-change document
     * @returns {object} updated model info (`status` / `messages` plus snapshot)
     *
     * @example
     * copasi.applyModelChanges({
     *   species: [
     *     { name: "X", initial_concentration: 2.0 },
     *     { op: "create", name: "Z", compartment: "compartment", initial_concentration: 1 },
     *     { op: "delete", name: "Y" }
     *   ]
     * });
     */
    applyModelChanges(changes) {
        if (typeof changes !== 'string') {
            changes = JSON.stringify(changes);
        }
        return JSON.parse(this.Module.applyModelChanges(changes));
    }

    /**
     * Returns the selection list.
     *
     * The selection list controls what will be in the output of the 
     * simulation calls. Entries that cannot be resolved are dropped when the
     * list is set, so reading it back returns only the recorded columns.
     * @type {string[]}
     */
    get selectionList() {
        return this._vectorToArray(this.Module.getSelectionList());
    }

    set selectionList(arg) 
    {
        var vector = new this.Module.StringVector();
        try {
            arg.forEach((item) => vector.push_back(item));
            this.Module.setSelectionList(vector);
        } finally {
            vector.delete();
        }
    }

    /**
     * Returns the selected values.
     * @type {number[]}
     */
    get selectedValues() {
        return this._vectorToArray(this.Module.getSelectedValues());
    }

    /**
     * Resets the selection list to the default values.
     *
     * By default floating species concentrations, as well as elements
     * with ODEs / assignments, are selected.
     */
    resetSelectionList() {
        this.Module.resetSelectionList();
    }

    /**
     * The jacobian as object.
     * @type {object}
     */
    get jacobian() {
        return JSON.parse(this.Module.getJacobian());
    }

    /**
     * Returns the jacobian as 2D array.
     * @type {number[][]}
     */
    get jacobian2D() {
        return this._vector2dToArray(this.Module.getJacobian2D());
    }

    /**
     * Returns the eigenvalues as 2D array.
     * @type {number[][]}
     */
    get eigenValues2D() {
        return this._vector2dToArray(this.Module.getEigenValues2D());
    }

    /**
     * The reduced jacobian as object.
     * @type {object}
     */
    get reducedJacobian() {
        return JSON.parse(this.Module.getJacobianReduced());
    }

    /**
     * Returns the reduced jacobian as 2D array.
     * @type {number[][]}
     */
    get reducedJacobian2D() {
        return this._vector2dToArray(this.Module.getJacobianReduced2D());
    }

    /**
     * Returns the eigenvalues of the reduced Jacobian as 2D array.
     * @type {number[][]}
     */
    get eigenValuesReduced2D() {
        return this._vector2dToArray(this.Module.getEigenValuesReduced2D());
    }

    /**
     * Retrieves the flux control coefficients for the model 
     * 
     * Note that computeMca must be called before this method
     * 
     * @param {bool} scaled indicating whether the scaled (true) or unscaled coefficients should be returned 
     * @returns {object} the flux control coefficients as object
     */
    getFluxControlCoefficients(scaled)
    {
        return JSON.parse(this.Module.getFluxControlCoefficients(scaled));
    }

    /**
     * Retrieves the flux control coefficients for the model as 2d array
     *
     * Note that computeMca must be called before this method
     *
     * @param {bool} scaled indicating whether the scaled (true) or unscaled coefficients should be returned 
     * @returns {number[][]} the flux control coefficients as 2D array
     */
    getFluxControlCoefficients2D(scaled)
    {
        return this._vector2dToArray(this.Module.getFluxControlCoefficients2D(scaled));
    }
    
    /**
     * Retrieves the concentration control coefficients for the model 
     * 
     * Note that computeMca must be called before this method
     * 
     * @param {bool} scaled indicating whether the scaled (true) or unscaled coefficients should be returned 
     * @returns {object} the concentration control coefficients as object
     */
    getConcentrationControlCoefficients(scaled)
    {
        return JSON.parse(this.Module.getConcentrationControlCoefficients(scaled));
    }

    /**
     * Retrieves the concentration control coefficients for the model as 2d array
     *
     * Note that computeMca must be called before this method
     *
     * @param {bool} scaled indicating whether the scaled (true) or unscaled coefficients should be returned 
     * @returns {number[][]} the concentration control coefficients as 2D array
     */
    getConcentrationControlCoefficients2D(scaled)
    {
        return this._vector2dToArray(this.Module.getConcentrationControlCoefficients2D(scaled));
    }

    /**
     * Retrieves the elasticities
     *
     * Note that computeMca must be called before this method
     * 
     * @param {bool} scaled indicating whether the scaled (true) or unscaled coefficients should be returned 
     * @returns {object} the elasticites as object
     */
    getElasticities(scaled)
    {
        return JSON.parse(this.Module.getElasticities(scaled));
    }

    /**
     * Returns the simulation results as object.
     *
     * Note that the time course tasks should have run first.
     * @type {object}
     */
    get simulationResults() {
        return JSON.parse(this.Module.getSimulationResults());
    }

    /**
     * Last simulation as a shared Float64Array.
     *
     * Layout is row-major: `data[step * cols + variable]`.
     * The array aliases WASM memory. It stays valid until the next
     * simulation, or any call that grows the WASM heap. Copy with
     * `data.slice()` to keep the numbers.
     *
     * @type {{rows: number, cols: number, data: Float64Array}}
     */
    get simulationMatrix() {
        return this.Module.getSimulationMatrix();
    }

    /**
     * Retrieves the elasticities as 2d array
     *
     * Note that computeMca must be called before this method
     * 
     * @param {bool} scaled indicating whether the scaled (true) or unscaled coefficients should be returned 
     * @returns {number[][]} the elasticities as 2D array
     */
    getElasticities2D(scaled)
    {
        return this._vector2dToArray(this.Module.getElasticities2D(scaled));
    }

    /**
     * Runs steady-state analysis.
     *
     * @param {boolean} stabilityAnalysis whether to perform stability analysis
     * @param {boolean} updateModel whether to update the model with steady-state values
     * @returns {number} closeness to steady state
     */
    steadyState(stabilityAnalysis = true, updateModel = true)
    {
        return this.Module.steadyState(stabilityAnalysis, updateModel);
    }

    /**
     * Computes metabolic control analysis.
     *
     * @param {boolean} performSteadyState whether to compute steady state first
     * @param {boolean} updateModel whether to update the model
     * @returns {boolean} true if MCA completed successfully
     */
    computeMca(performSteadyState = true, updateModel = true)
    {
        return this.Module.computeMca(performSteadyState, updateModel);
    }

    /**
     * The MCA protocol as String.
     * @type {string}
     */
    get mcaProtocol() {
        return this.Module.getMcaProtocol();
    }

    /**
     * Runs the Linear Noise Approximation
     * @param {bool} useInitialValues indicating whether the initial values should be used
     * @returns {boolean} true if the LNA was run successfully
     */
    runLNA(useInitialValues = true)
    {
        return this.Module.runLNA(useInitialValues);
    }

    /**
     * Retrieves the results of the Linear Noise Approximation
     * @param {bool} scaled indicating whether the scaled (true) or unscaled results should be returned
     * @returns {object} the results of the LNA as object
     *
     * ```json
     * {
     *   "status": "Steady State found.",
     *   "covariance_matrix": {
     *     "rows": ["X", "Y"],
     *     "columns": ["X", "Y"],
     *     "values": [[...], ...]
     *   },
     *   "reduced_covariance_matrix": { ... },
     *   "reduced_b_matrix": { ... }
     * }
     * ```
     */
    getLNAResults(scaled = true)
    {
        return JSON.parse(this.Module.getLNAResults(scaled));
    }

    /**
     * Runs the Lyapunov Exponents task with its current settings (see
     * `getTaskSettings('Lyapunov Exponents')` / `setTaskSettings`).
     * @param {boolean} useInitialValues whether to start from the initial values
     * @returns {boolean} true if the exponents were calculated; on failure
     *   `getLyapunovResults()` returns the messages
     */
    runLyapunov(useInitialValues = true)
    {
        return this.Module.runLyapunov(useInitialValues);
    }

    /**
     * Retrieves the results of the last Lyapunov exponents run
     * @returns {object} the results as object
     *
     * ```json
     * {
     *   "status": "success",
     *   "exponents": [0.0012, -0.53],
     *   "sum": -0.5288,
     *   "divergence": -0.529
     * }
     * ```
     *
     * `divergence` is present only when it was requested. After a failed run,
     * or before any run: `{ "status": "error", "messages": "..." }`.
     */
    getLyapunovResults()
    {
        return JSON.parse(this.Module.getLyapunovResults());
    }

    /**
     * Returns the conserved moieties (mass conservation relations) of the
     * model. No task is run: COPASI determines them when the model changes.
     * @returns {object[]} one entry per moiety
     *
     * ```json
     * [
     *   {
     *     "dependent_species": "IKKIkBb-NF-kB",
     *     "total_amount": 0.1,
     *     "total_number": 6.02214076e+16,
     *     "unit": "µmol",
     *     "expression": "IKKIkBb-NF-kB + NF-kB + NF-kBn + ..."
     *   }
     * ]
     * ```
     *
     * The totals use the current initial values: `total_amount` in the
     * model's quantity unit (`unit`), `total_number` in particles. They can be
     * negative when members have negative coefficients.
     */
    getMoieties()
    {
        return JSON.parse(this.Module.getMoieties());
    }

    /**
     * Runs the Elementary Flux Modes task and returns the modes. An
     * elementary flux mode is a minimal set of reactions that can carry a
     * steady-state flux.
     *
     * ```json
     * [
     *   {
     *     "index": 0,
     *     "reaction_name": ["1 * R3", "1 * R2"],
     *     "reversible": false,
     *     "net_reaction": "B -> D",
     *     "internal_species": "Y, X",
     *     "reactions": [{ "name": "R3", "coefficient": 1 }, { "name": "R2", "coefficient": 1 }]
     *   }
     * ]
     * ```
     *
     * `reaction_name` prints the coefficients rounded to integers;
     * `reactions` has the exact values.
     * @returns {object[]} the flux modes; empty on error, with the reason in
     *          {@link COPASI#getMessages}
     */
    getElementaryFluxModes()
    {
        return JSON.parse(this.Module.getElementaryFluxModes());
    }

    /**
     * Returns the settings of the sensitivities task (also returned by
     * `getTaskSettings('Sensitivities')`). The keys follow COPASI's Python
     * package basico.
     *
     * ```json
     * {
     *   "update_model": false,
     *   "scheduled": false,
     *   "method": { "Delta factor": 0.001, "Delta minimum": 1e-12, "name": "Sensitivities Method" },
     *   "sub_task": "Steady State",
     *   "effect": "Non-Constant Concentrations of Species",
     *   "cause": "All Parameter Values",
     *   "secondary_cause": "Not Set"
     * }
     * ```
     * @returns {object} the sensitivities settings
     */
    getSensitivitySettings()
    {
        return JSON.parse(this.Module.getSensitivitySettings());
    }

    /**
     * Changes the sensitivities task (also reached through
     * `setTaskSettings('Sensitivities', ...)`). Only the keys given change.
     *
     * `sub_task` is one of `Evaluation`, `Steady State`, `Time Series`,
     * `Parameter Estimation`, `Optimization`, `Cross Section` (also
     * `Steady-State` and `Time-Course`). `effect`, `cause` and
     * `secondary_cause` are object list names as COPASI shows them (e.g.
     * `Non-Constant Concentrations of Species`, `All Parameter Values`), CNs,
     * or display names of single objects (`[X]`, `[A]_0`, `(R1).k1`). Lists
     * the subtask does not offer are rejected (see
     * {@link COPASI#getSensitivityOptions}); the effect cannot be `Not Set`;
     * `Not Set` as secondary cause removes it. On failure nothing changes.
     * @param {object|string} settings the settings as object or JSON string
     * @returns {boolean} true if successful; otherwise the reason is in
     *          {@link COPASI#getMessages}
     */
    setSensitivitySettings(settings)
    {
        if (typeof settings !== 'string') {
            settings = JSON.stringify(settings);
        }
        return this.Module.setSensitivitySettings(settings);
    }

    /**
     * Returns the names {@link COPASI#setSensitivitySettings} accepts for a
     * sub_task, in COPASI's order:
     *
     * ```json
     * { "sub_task": "Steady State",
     *   "sub_tasks": ["Evaluation", "Steady State", "Time Series",
     *                 "Parameter Estimation", "Optimization", "Cross Section"],
     *   "effects": ["Single Object", "All Variables of the model", ...],
     *   "causes": ["Not Set", "Single Object", "Local Parameter Values", ...] }
     * ```
     *
     * `Single Object` stands for one object given by CN or display name.
     * `secondary_cause` accepts the names of `causes`.
     * @param {string|null} [subTask=null] the sub_task; null for the current one
     * @returns {object} the options; `{}` for an unknown sub_task (reason in
     *          {@link COPASI#getMessages})
     */
    getSensitivityOptions(subTask = null)
    {
        return JSON.parse(this.Module.getSensitivityOptions(subTask ?? ''));
    }

    /**
     * Runs the sensitivities task with its current settings.
     * @param {boolean} [useInitialValues=true] whether to start from the initial values
     * @returns {boolean} true on success; on failure
     *   {@link COPASI#getSensitivityResults} returns the messages
     */
    runSensitivities(useInitialValues = true)
    {
        return this.Module.runSensitivities(useInitialValues);
    }

    /**
     * Returns the results of the last sensitivities run.
     *
     * ```json
     * {
     *   "status": "success",
     *   "scaled": {
     *     "dimensions": [
     *       { "description": "Target functions, ...", "names": ["[X]", "[Y]"] },
     *       { "description": "Variables 1, ...", "names": ["(R1).k1", "(R4).k1"] }
     *     ],
     *     "values": [[1, -1], [-1, 1]]
     *   },
     *   "unscaled": { ... },
     *   "summarized": { ... }
     * }
     * ```
     *
     * There is one dimension for each of effect, cause and secondary cause
     * that has more than one element, in that order; `values` is nested once
     * per dimension (a number when there is none). `summarized` (the 2-norm
     * over the effects) is there only when the effect is a list. Errors:
     * `{ "status": "error", "messages": "..." }` (`"no results"` before a run).
     * @returns {object} the results
     */
    getSensitivityResults()
    {
        return JSON.parse(this.Module.getSensitivityResults());
    }

    /**
     * The scaled sensitivities of the last run (see
     * {@link COPASI#getSensitivityResults}).
     * @param {boolean} [runFirst=false] run the task first
     * @returns {object|null} the scaled result, or null when there is none
     */
    getScaledSensitivities(runFirst = false)
    {
        return this._sensitivityResult('scaled', runFirst);
    }

    /**
     * The unscaled sensitivities of the last run (see
     * {@link COPASI#getSensitivityResults}).
     * @param {boolean} [runFirst=false] run the task first
     * @returns {object|null} the unscaled result, or null when there is none
     */
    getUnscaledSensitivities(runFirst = false)
    {
        return this._sensitivityResult('unscaled', runFirst);
    }

    /**
     * The summarized sensitivities of the last run: the 2-norm of the scaled
     * result over the effects (see {@link COPASI#getSensitivityResults}).
     * @param {boolean} [runFirst=false] run the task first
     * @returns {object|null} the summarized result, or null when there is
     *          none (e.g. the effect is a single object)
     */
    getSummarizedSensitivities(runFirst = false)
    {
        return this._sensitivityResult('summarized', runFirst);
    }

    _sensitivityResult(key, runFirst)
    {
        if (runFirst) {
            this.runSensitivities();
        }
        const results = this.getSensitivityResults();
        return results.status === 'success' && key in results ? results[key] : null;
    }

    /**
     * Returns the settings of the parameter scan task (also returned by
     * `getTaskSettings('Scan')`). The keys follow COPASI's Python package
     * basico.
     *
     * ```json
     * {
     *   "update_model": false,
     *   "scheduled": false,
     *   "subtask": "Steady-State",
     *   "output_during_subtask": false,
     *   "output_specification": [],
     *   "continue_from_current_state": false,
     *   "continue_on_error": false,
     *   "scan_items": [
     *     { "type": "scan", "num_steps": 8, "log": true, "min": 0.01, "max": 100,
     *       "values": [], "use_values": false,
     *       "item": "Values[k].InitialValue", "cn": "CN=Root,..." },
     *     { "type": "repeat", "num_steps": 500 },
     *     { "type": "random", "num_steps": 0, "log": false, "min": 0.1, "max": 0.4,
     *       "distribution": "uniform", "item": "[S]_0", "cn": "CN=Root,..." },
     *     { "type": "parameter_set", "num_steps": 2, "parameter_sets": ["a", "b"] }
     *   ]
     * }
     * ```
     *
     * Items are nested: for each value of the first item all values of the
     * next are processed, and the subtask runs at every point. For random
     * items `min`/`max` are: uniform lower/upper bound, normal mean/standard
     * deviation, poisson mean (`max` unused), gamma shape/scale.
     * @returns {object} the scan settings
     */
    getScanSettings()
    {
        return JSON.parse(this.Module.getScanSettings());
    }

    /**
     * Changes the parameter scan task (also reached through
     * `setTaskSettings('Scan', ...)`). Only the keys given change;
     * `scan_items` replaces all items.
     *
     * An item's object is given by its display name (`item`, or `name`) or,
     * when that does not resolve, its CN (`cn`, or `object_cn`); a model
     * entity such as `Values[k]` means its initial value. Giving `values`
     * turns `use_values` on. `output_specification` lists when the subtask
     * writes output: any of `Before`, `During`, `After` (empty: one row per
     * subtask run). When the subtask changes and it is not given, it becomes
     * `['During']` for Time-Course and Cross Section and empty for the other
     * subtasks, as in COPASI. Everything is checked first: on failure nothing
     * changes.
     * @param {object|string} settings the settings as object or JSON string
     * @returns {boolean} true if successful; otherwise the reason is in
     *          {@link COPASI#getMessages}
     */
    setScanSettings(settings)
    {
        if (typeof settings !== 'string') {
            settings = JSON.stringify(settings);
        }
        return this.Module.setScanSettings(settings);
    }

    /**
     * Returns the scan items (see {@link COPASI#getScanSettings}).
     * @returns {object[]} the scan items
     */
    getScanItems()
    {
        return JSON.parse(this.Module.getScanItems());
    }

    /**
     * Replaces the scan items (see {@link COPASI#setScanSettings}).
     * @param {object[]|string} items the items as array or JSON string
     * @returns {boolean} true if successful; otherwise the reason is in
     *          {@link COPASI#getMessages}
     */
    setScanItems(items)
    {
        if (typeof items !== 'string') {
            items = JSON.stringify(items);
        }
        return this.Module.setScanItems(items);
    }

    /**
     * Appends one scan item (see {@link COPASI#setScanSettings}).
     * @param {object|string} item the item as object or JSON string
     * @returns {boolean} true if successful; otherwise the reason is in
     *          {@link COPASI#getMessages}
     */
    addScanItem(item)
    {
        if (typeof item !== 'string') {
            item = JSON.stringify(item);
        }
        return this.Module.addScanItem(item);
    }

    /**
     * Runs the parameter scan task and returns the recorded values.
     *
     * ```json
     * {
     *   "status": "success",
     *   "num_variables": 2,
     *   "recorded_steps": 3,
     *   "titles": ["[A]_0", "[X]"],
     *   "run_starts": [0],
     *   "columns": [[0.5, 1, 2], [0.5, 1, 2]]
     * }
     * ```
     *
     * Without subtask output there is one row per successful subtask run (a
     * failed run writes no row; its message is in `messages`). With subtask
     * output, the rows the subtask writes before, during and after each run.
     * `run_starts` lists the row where each block starts: a new block begins
     * after each subtask run that writes output. Errors:
     * `{ "status": "error", "messages": "..." }`.
     * @param {string[]} [output] names to record: display names (`[S]_0`,
     *        `Values[k]`), CNs, or the names the selection list accepts;
     *        default: the current selection list
     * @param {object|string} [settings] scan settings to apply first (see
     *        {@link COPASI#setScanSettings})
     * @returns {object} the recorded values
     */
    runScan(output = null, settings = null)
    {
        if (settings !== null && settings !== undefined) {
            if (!this.setScanSettings(settings)) {
                return { status: 'error', messages: this.getMessages() };
            }
        }
        const outputJson = output === null || output === undefined ? '' : JSON.stringify(output);
        return JSON.parse(this.Module.runScan(outputJson));
    }

    /**
     * Retrieves the task settings for the given task.
     *
     * For Optimization, Metabolic Control Analysis, Linear Noise
     * Approximation, Scan and Sensitivities this is the same as
     * {@link COPASI#optSettings}, `getMcaSettings`, `getLNASettings`,
     * {@link COPASI#getScanSettings} and {@link COPASI#getSensitivitySettings}.
     * @param {string} taskName the name of the task to get
     * @returns {object} the settings of the task as object
     */
    getTaskSettings(taskName)
    {
        return JSON.parse(this.Module.getTaskSettings(taskName));
    }
    
    /**
     * Sets the task settings for the given task.
     *
     * Optimization, Metabolic Control Analysis, Linear Noise Approximation,
     * Scan and Sensitivities are set as by {@link COPASI#optSettings},
     * `setMcaSettings`, `setLNASettings`, {@link COPASI#setScanSettings} and
     * {@link COPASI#setSensitivitySettings}. A method name that is not valid
     * for the task fails the call and changes nothing.
     * @param {string} taskName the name of the task to set
     * @param {object|string} settings the settings as object or json string
     * @returns {boolean} true if successful; otherwise the reason is in
     *          {@link COPASI#getMessages}
     */
    setTaskSettings(taskName, settings)
    {
        if (typeof settings !== 'string') {
            settings = JSON.stringify(settings);
        }
        return this.Module.setTaskSettings(taskName, settings);
    }
    
    /**
     * Clears the last recorded messages from the COPASI library
     */
    clearMessages()
    {
        this.Module.clearMessages();
    }

    /**
     * Returns the status of the last stability analysis.
     *
     * @returns {string} the status of the last stability analysis
     */
    getStabilityAnalysis() {
        return this.Module.getStabilityAnalysis();
    }

    /**
     * Returns the steady state protocol.
     *
     * @returns {string} the steady state protocol
     */
    getSteadyStateProtocol() {
        return this.Module.getSteadyStateProtocol();
    }

    /**
     * Returns the status of the last steady-state run.
     *
     * @returns {string} the status of the last steady-state run
     */
    getSteadyStateStatus() {
        return this.Module.getSteadyStateStatus();
    }

    /**
     * Returns the names of all available methods for a task.
     *
     * @param {string} taskName the name of the task to get the available methods for
     * @returns {string[]} the names of all available methods for the task
     */
    getAvailableMethods(taskName) {
        return this._vectorToArray(this.Module.getAvailableMethods(taskName));
    }

    /**
     * Sets the method for the given task
     * @param {string} taskName the name of the task to set the method for
     * @param {string} methodName the name of the method to set
     * @returns {boolean} true if successful
     */
    setMethod(taskName, methodName) {
        return this.Module.setMethod(taskName, methodName);
    }

    /**
     * The stoichiometry matrix as object.
     * @type {object}
     */
    get stoichiometryMatrix() {
        return JSON.parse(this.Module.getStoichiometryMatrix(false));
    }

    /**
     * The reduced stoichiometry matrix as object.
     * @type {object}
     */
    get reducedStoichiometryMatrix() {
        return JSON.parse(this.Module.getStoichiometryMatrix(true));
    }


    /**
     * The link matrix as object.
     * @type {object}
     */
    get linkMatrix() {
        return JSON.parse(this.Module.getLinkMatrix());
    }

    /**
     * runs the optimization task with the current settings
     * @param {boolean} useInitialValues whether to use initial values
     * @returns {boolean} true if successful
     */
    runOptimization(useInitialValues = true) {
        return this.Module.runOptimization(useInitialValues);
    }


    /**
     * The optimization items.
     *
     * Each entry has `name`, `object_cn`, `lower`, `upper` and `start`.
     * Bounds are numbers when finite, otherwise strings: `"-inf"`, `"inf"`,
     * a percentage such as `"-10%"`, or the CN of a model object. When a bound
     * references a model object, `lower_name` / `upper_name` give its display
     * name. On assignment, `lower_name` / `upper_name` are resolved to a CN
     * when `lower` / `upper` are missing, null or empty, so a bound can be set
     * by display name alone. The value returned by the getter can be assigned
     * back unchanged. The same format applies to {@link COPASI#optConstraints},
     * {@link COPASI#fitItems} and {@link COPASI#fitConstraints}. Fit items and
     * fit constraints also have `affected` and `affected_validation`: the names
     * of the experiments and validation experiments the entry applies to.
     * Constraints have no `start`. Assigning returns false if an entry could
     * not be resolved.
     *
     * ```json
     * [
     *   { "lower": "CN=Root,Model=...,Reference=InitialValue", "lower_name": "Values[xmin].InitialValue",
     *     "upper": 6.0, "start": 1.0,
     *     "name": "Values[x1]", "object_cn": "CN=Root,Model=...,Reference=InitialValue" }
     * ]
     * ```
     * @type {object}
     */
    get optItems() {
        return JSON.parse(this.Module.getOptItems());
    }

    set optItems(jsonString) {
        // serialize the input if it is an object
        if (typeof jsonString !== "string") {
            jsonString = JSON.stringify(jsonString);
        }    
        return this.Module.setOptItems(jsonString);
    }

    /** 
     * The optimization constraints as object.
     * @type {object}
     */
    get optConstraints() {
        return JSON.parse(this.Module.getOptConstraints());
    }

    set optConstraints(jsonString) {
        // serialize the input if it is an object
        if (typeof jsonString !== "string") {
            jsonString = JSON.stringify(jsonString);
        }    
        return this.Module.setOptConstraints(jsonString);
    }

    /**
     * The optimization solution.
     *
     * ```json
     * [
     *   {
     *     "name": "Values[x1]",
     *     "lower": -6.0,
     *     "upper": 6.0,
     *     "sol": 3.0
     *   }
     * ]
     * ```
     * @type {object}
     */
    get optSolution() {
        return JSON.parse(this.Module.getOptSolution());
    }

    /**
     * Information about the last optimization run.
     *
     * ```json
     * {
     *   "obj": 0.0,
     *   "f_evals": 42,
     *   "failed_evals_exception": 0,
     *   "failed_evals_nan": 0,
     *   "constraint_evals": 0,
     *   "failed_constraint_evals": 0,
     *   "cpu_time": 0.01,
     *   "evals_per_sec": 4200.0
     * }
     * ```
     * @type {object}
     */
    get optStatistic() {
        return JSON.parse(this.Module.getOptStatistic());
    }

    /**
     * runs the parameter estimation task with the current settings
     * @param {boolean} useInitialValues whether to use initial values
     * @returns {boolean} true if successful
     */
    runParameterEstimation(useInitialValues = true) {
        return this.Module.runParameterEstimation(useInitialValues);
    }

    
    /**
     * The solution found for the fit parameters.
     *
     * ```json
     * [
     *   {
     *     "name": "(R1).k2",
     *     "lower": 1e-6,
     *     "upper": 1e6,
     *     "sol": 4.0,
     *     "affected": []
     *   }
     * ]
     * ```
     * @type {object}
     */
    get fitSolution() {
        return JSON.parse(this.Module.getFitSolution());
    }

    /**
     * The correlation matrix as object.
     * ```json
     * {
     *   "columns": [
     *     "'(v1).k'",
     *     "'(v2).k1'"
     *   ],
     *   "rows": [
     *     "'(v1).k'",
     *     "'(v2).k1'"
     *   ],
     *   "values": [
     *     [
     *       0.9999999999999999,
     *       0.9807337357504254
     *     ],
     *     [
     *       0.9807337357504254,
     *       0.9999999999999999
     *     ]
     *   ]
     * }```
     * @type {object}
     */
    get correlationMatrix() {
        return JSON.parse(this.Module.getCorrelationMatrix());
    }


    /**
     * The Fischer information matrix as object.
     * 
     * This includes, the fisher information matrix, the eigenvalues and the eigenvectors. 
     * both scaled and unscaled as data arrays.
     * 
     * ```json
     * {
     *    "fim": {
     *      "columns": [
     *        "'(v1).k'",
     *        "'(v2).k1'"
     *      ],
     *      "rows": [
     *        "'(v1).k'",
     *        "'(v2).k1'"
     *      ],
     *      "values": [
     *        [
     *          0.24181093286002556,
     *          -0.3990170323770476
     *        ],
     *        [
     *          -0.3990170323770476,
     *          0.6845492624601023
     *        ]
     *      ]
     *    },
     *    "fim_eigenvalues": {
     *      "columns": [
     *        "1"
     *      ],
     *      "rows": [
     *        "1",
     *        "2"
     *      ],
     *      "values": [
     *        [
     *          0.00687000654739478
     *        ],
     *        [
     *          0.9194901887727329
     *        ]
     *      ]
     *    },
     *    "fim_eigenvectors": {
     *      "columns": [
     *        "'(v1).k'",
     *        "'(v2).k1'"
     *      ],
     *      "rows": [
     *        "1",
     *        "2"
     *      ],
     *      "values": [
     *        [
     *          -0.8617217634867894,
     *          -0.5073811213803857
     *        ],
     *        [
     *          -0.5073811213803857,
     *          0.8617217634867894
     *        ]
     *      ]
     *    },
     *    "scaled_fim": {
     *      "columns": [
     *        "'(v1).k'",
     *        "'(v2).k1'"
     *      ],
     *      "rows": [
     *        "'(v1).k'",
     *        "'(v2).k1'"
     *      ],
     *      "values": [
     *        [
     *          1.2437725097746164,
     *          -1.28974037014191
     *        ],
     *        [
     *          -1.28974037014191,
     *          1.3904693009022884
     *        ]
     *      ]
     *    },
     *    "scaled_fim_eigenvalues": {
     *      "columns": [
     *        "1"
     *      ],
     *      "rows": [
     *        "1",
     *        "2"
     *      ],
     *      "values": [
     *        [
     *          0.02529653279178934
     *        ],
     *        [
     *          2.608945277885115
     *        ]
     *      ]
     *    },
     *    "scaled_fim_eigenvectors": {
     *      "columns": [
     *        "'(v1).k'",
     *        "'(v2).k1'"
     *      ],
     *      "rows": [
     *        "1",
     *        "2"
     *      ],
     *      "values": [
     *        [
     *          -0.7269040246878076,
     *          -0.6867390617204377
     *        ],
     *        [
     *          -0.6867390617204377,
     *          0.7269040246878076
     *        ]
     *      ]
     *    }
     *  }"
     * ```
     * @type {object}
     */
    get fischerInformationMatrix() {
        return JSON.parse(this.Module.getFim());
    }

    /**
     * Returns the fit items as object.
     * @type {object}
     */
    get fitItems() {
        return JSON.parse(this.Module.getFitItems());
    }

    set fitItems(jsonString) {
        // serialize the input if it is an object
        if (typeof jsonString !== "string") {
            jsonString = JSON.stringify(jsonString);
        }    
        return this.Module.setFitItems(jsonString);
    }
    
    /**
     * The fit constraints as object.
     * @type {object}
     */
    get fitConstraints() {
        return JSON.parse(this.Module.getFitConstraints());
    }

    set fitConstraints(jsonString) {
        // serialize the input if it is an object
        if (typeof jsonString !== "string") {
            jsonString = JSON.stringify(jsonString);
        }    
        return this.Module.setFitConstraints(jsonString);
    }

    /**
     * Information about the last parameter estimation run.
     *
     * ```json
     * {
     *   "obj": 0.0,
     *   "rms": 0.0,
     *   "sd": 0.0,
     *   "f_evals": 42,
     *   "failed_evals_exception": 0,
     *   "failed_evals_nan": 0,
     *   "constraint_evals": 0,
     *   "failed_constraint_evals": 0,
     *   "cpu_time": 0.01,
     *   "evals_per_sec": 4200.0,
     *   "data_points": 100,
     *   "valid_data_points": 100
     * }
     * ```
     * @type {object}
     */
    get fitStatistic() {
        return JSON.parse(this.Module.getFitStatistic());
    }

    /**
     * Settings for the parameter estimation task.
     *
     * In addition to the fields returned by {@link COPASI#getTaskSettings},
     * this includes the fit items, constraints and data filenames.
     * @type {object}
     */
    get fitSettings() {
        return JSON.parse(this.Module.getFitSettings());
    }

    /**
     * Settings for the optimization task.
     *
     * In addition to the fields returned by {@link COPASI#getTaskSettings},
     * this includes the objective function, subtask, optimization items
     * and constraints.
     *
     * The setter takes the same format, as object or JSON string. Only the
     * keys given are changed; `items` and `constraints` replace the lists.
     * `method.name` switches the method first, the other `method` keys then
     * apply to the new method.
     *
     * The objective may be written with display names in braces, with
     * COPASI CNs in angle brackets (as in a .cps file), or mixed:
     *
     * ```
     * "(sqrt({TaskList[Linear Noise Approximation].Covariance matrix[P][P]})/{P.ParticleNumber}-0.12)^2"
     * "<CN=Root,Model=...,Vector=Values[k],Reference=InitialValue>*2"
     * ```
     *
     * A name without a reference stands for the value: `{Values[k]}` is the
     * current value, `{Values[k].InitialValue}` the initial one, `{P}` the
     * concentration. Task results such as
     * `{TaskList[...].Covariance matrix[P][P]}` may be used before the task
     * has run.
     *
     * Invalid settings change nothing; the reason is in
     * {@link COPASI#getMessages}.
     * @type {object}
     */
    get optSettings() {
        return JSON.parse(this.Module.getOptSettings());
    }

    set optSettings(settings) {
        if (typeof settings !== "string") {
            settings = JSON.stringify(settings);
        }
        this.Module.setOptSettings(settings);
    }

    /**
     * Runs the named task.
     *
     * @param {string} taskName the name of the task to run
     * @param {boolean} [useInitialValues=true] if true the initial values are used,
     *        otherwise the current state is used
     * @returns {boolean} true if the task was run successfully
     */
    runTask(taskName, useInitialValues = true) {
        return this.Module.runTask(taskName, useInitialValues);
    }

    /**
     * Definitions of all parameter estimation experiments.
     *
     * Each entry has the same format as {@link COPASI#getExperimentDefinition}.
     * @type {object[]}
     */
    get experimentDefinitions() {
        return JSON.parse(this.Module.getExperimentDefinitions());
    }

    /**
     * Sets the definition of an experiment from an object or JSON string.
     *
     * @param {string} experimentName the name of the experiment to set the definition for
     * @param {object|string} experimentDefinition the definition as object or JSON string,
     *        in the same format as {@link COPASI#getExperimentDefinition}
     * @returns {boolean} true if the experiment data could be read with the
     *          new definition; false for an unknown experiment or an invalid
     *          definition (nothing set), or if the data cannot be read (the
     *          definition is set, e.g. rows not in the current file)
     */
    setExperimentDefinition(experimentName, experimentDefinition) {
        return this.Module.setExperimentDefinition(experimentName, this._toJson(experimentDefinition));
    }

    /**
     * Returns the definition of an experiment.
     *
     * @param {string} experimentName the name of the experiment to get the definition for
     * @returns {object} the experiment definition
     *
     * ```json
     * {
     *     "name": "Experiment 1",
     *     "filename": "data.csv",
     *     "type": "Time-Course" | "Steady-State",
     *     "separator": "\t",
     *     "first_row": 1,
     *     "last_row": 10,
     *     "weight_method": "Mean" | "Mean Square" | "Standard Deviation" | "Value Scaling",
     *     "normalize_per_experiment": false,
     *     "num_rows": 10,
     *     "num_cols": 3,
     *     "mapping": [
     *       { "object_cn": "CN=Root,Model=...,Vector=Metabolites[S],Reference=InitialConcentration",
     *         "role": "independent", "name": "[S]_0", ... },
     *       { "object_cn": "...", "role": "Time", ... },
     *       { "object_cn": "CN=Root,Model=...,Vector=Values[signal],Reference=Value",
     *         "role": "dependent", "name": "Values[signal]", ... }
     *     ]
     * }
     * ```
     *
     * The position of an entry in `mapping` is its column in the data file.
     * `role` is one of `"ignored"`, `"independent"`, `"dependent"` or `"Time"`.
     */
    getExperimentDefinition(experimentName) {
        return JSON.parse(this.Module.getExperimentDefinition(experimentName));
    }

    /**
     * Names of all parameter estimation experiments.
     * @type {string[]}
     */
    get experimentNames() {
        return this._vectorToArray(this.Module.getExperimentNames());
    }

    /**
     * Sets the data filename of an experiment. The file has to exist.
     *
     * @param {string} experimentName the name of the experiment to set the filename for
     * @param {string} experimentFilename the name of the file to use
     * @returns {boolean} true if the experiment data could be read from the
     *          file; false for an unknown experiment, a missing file, or data
     *          that cannot be read (the file name is set in that case)
     */
    setExperimentFilename(experimentName, experimentFilename) {
        return this.Module.setExperimentFilename(experimentName, experimentFilename);
    }

    /**
     * Returns the current fit of each experiment against the model.
     *
     * @param {boolean} [computeCurrentSolution=true] if true, the current
     *        parameter estimation values are applied to the model first so that
     *        subsequent experiment simulations use the current parameter values
     * @returns {object[]} the current fit for each experiment; empty if no
     *          solution is available (`computeCurrentSolution` is false and
     *          there was no fit or {@link COPASI#computeCurrentFitSolution} yet)
     */
    getCurrentFit(computeCurrentSolution = true) {
        return JSON.parse(this.Module.getCurrentFit(computeCurrentSolution));
    }

    /**
     * Applies the current parameter estimation values to the model.
     *
     * Runs the statistics of the parameter estimation task, so that
     * {@link COPASI#computeFitTrajectory} and {@link COPASI#computeFitSteadyState}
     * simulate with the current fit parameter values.
     *
     * @returns {boolean} true if successful
     */
    computeCurrentFitSolution() {
        return this.Module.computeCurrentFitSolution();
    }

    /**
     * Simulates a time-course experiment with the current model state.
     *
     * Call {@link COPASI#computeCurrentFitSolution} first to use the current
     * fit parameter values.
     *
     * @param {string} experimentName the name of the experiment to simulate
     * @returns {object|null} `name`, `type`, `exp_data`, `dependent_cn` and
     *          `simulated_data` of the experiment, or null if the experiment
     *          does not exist or could not be simulated
     */
    computeFitTrajectory(experimentName) {
        return this._parseOrNull(this.Module.computeFitTrajectory(experimentName));
    }

    /**
     * Computes the steady state for a steady-state experiment with the current
     * model state.
     *
     * Call {@link COPASI#computeCurrentFitSolution} first to use the current
     * fit parameter values.
     *
     * @param {string} experimentName the name of the experiment to simulate
     * @returns {object|null} `name`, `type`, `exp_data`, `dependent_cn` and
     *          `simulated_data` of the experiment, or null if the experiment
     *          does not exist or could not be computed
     */
    computeFitSteadyState(experimentName) {
        return this._parseOrNull(this.Module.computeFitSteadyState(experimentName));
    }

    /**
     * Returns the data of an experiment, as read from its data file.
     *
     * Each row holds the time (for time-course experiments), then the
     * dependent columns, then (if requested) the independent columns. This is
     * the order of the mapping types, not necessarily the column order of the
     * data file.
     *
     * @param {string} experimentName the name of the experiment
     * @param {boolean} [includeIndependent=true] whether to include the
     *        independent columns
     * @returns {number[][]} one array per data row; empty if the experiment
     *          does not exist
     */
    getExperimentData(experimentName, includeIndependent = true) {
        return this._vector2dToArray(this.Module.getExperimentData(experimentName, includeIndependent));
    }

    /**
     * Replaces the data of an experiment.
     *
     * Writes the rows to `fileName` (overwriting it) with the experiment's
     * separator, and points the experiment at that file. Each row must follow
     * the column layout of the experiment's mapping (see
     * {@link COPASI#getExperimentDefinition}): `data[row][column]`. If the
     * experiment has a header row, its column names are written first.
     *
     * @param {string} experimentName the name of the experiment
     * @param {string} fileName the file to write (in the WASM file system)
     * @param {number[][]} data the rows to write; must not be empty
     * @returns {boolean} true if successful
     */
    setExperimentData(experimentName, fileName, data) {
        return this._withRows(data, (rows) => this.Module.setExperimentData(experimentName, fileName, rows));
    }

    /**
     * Names of all validation experiments (the cross validation set of the
     * parameter estimation).
     * @type {string[]}
     */
    get validationNames() {
        return this._vectorToArray(this.Module.getValidationNames());
    }

    /**
     * Definitions of all validation experiments, see
     * {@link COPASI#getValidationDefinition}.
     * @type {object[]}
     */
    get validationDefinitions() {
        return JSON.parse(this.Module.getValidationDefinitions());
    }

    /**
     * Returns the definition of a validation experiment: the format of
     * {@link COPASI#getExperimentDefinition}, plus `weight` and `threshold` of
     * the validation set (the same in every validation definition).
     *
     * @param {string} experimentName the name of the validation experiment
     * @returns {object|null} the definition, or null if there is no such
     *          validation experiment
     */
    getValidationDefinition(experimentName) {
        return JSON.parse(this.Module.getValidationDefinition(experimentName));
    }

    /**
     * Sets the definition of a validation experiment, in the format of
     * {@link COPASI#setExperimentDefinition}. The optional `weight` and
     * `threshold` change the settings of the validation set.
     *
     * @param {string} experimentName the name of the validation experiment
     * @param {object|string} definition the definition as object or JSON string
     * @returns {boolean} true if the data could be read with the new
     *          definition (see {@link COPASI#setExperimentDefinition})
     */
    setValidationDefinition(experimentName, definition) {
        return this.Module.setValidationDefinition(experimentName, this._toJson(definition));
    }

    /**
     * Sets the data filename of a validation experiment. The file has to exist.
     *
     * @param {string} experimentName the name of the validation experiment
     * @param {string} fileName the name of the file to use
     * @returns {boolean} true if the data could be read from the file (see
     *          {@link COPASI#setExperimentFilename})
     */
    setValidationFilename(experimentName, fileName) {
        return this.Module.setValidationFilename(experimentName, fileName);
    }

    /**
     * Returns the data of a validation experiment, in the format of
     * {@link COPASI#getExperimentData}.
     *
     * @param {string} experimentName the name of the validation experiment
     * @param {boolean} [includeIndependent=true] whether to include the
     *        independent columns
     * @returns {number[][]} one array per data row; empty if there is no such
     *          validation experiment
     */
    getValidationData(experimentName, includeIndependent = true) {
        return this._vector2dToArray(this.Module.getValidationData(experimentName, includeIndependent));
    }

    /**
     * Replaces the data of a validation experiment, as
     * {@link COPASI#setExperimentData} does for experiments.
     *
     * @param {string} experimentName the name of the validation experiment
     * @param {string} fileName the file to write (in the WASM file system)
     * @param {number[][]} data the rows in the column layout of the mapping;
     *        must not be empty
     * @returns {boolean} true if successful
     */
    setValidationData(experimentName, fileName, data) {
        return this._withRows(data, (rows) => this.Module.setValidationData(experimentName, fileName, rows));
    }

    /**
     * Settings of the validation set: `{ weight, threshold }`. The weight
     * (0 to 1) scales the validation objective; the threshold is the number of
     * validation failures after which the fit stops.
     * @type {{weight: number, threshold: number}}
     */
    get validationSettings() {
        return JSON.parse(this.Module.getValidationSettings());
    }

    /**
     * Sets the settings of the validation set; both keys are optional.
     *
     * @param {object|string} settings `{ weight, threshold }` as object or JSON
     *        string; weight from 0 to 1, threshold an unsigned integer
     * @returns {boolean} true if successful
     */
    setValidationSettings(settings) {
        return this.Module.setValidationSettings(this._toJson(settings));
    }

    /**
     * Simulates a time-course validation experiment with the current model
     * state, see {@link COPASI#computeFitTrajectory}.
     *
     * @param {string} experimentName the name of the validation experiment
     * @returns {object|null} the result, or null if there is no such
     *          validation experiment
     */
    computeValidationTrajectory(experimentName) {
        return this._parseOrNull(this.Module.computeValidationTrajectory(experimentName));
    }

    /**
     * Computes the steady state for a steady-state validation experiment, see
     * {@link COPASI#computeFitSteadyState}.
     *
     * @param {string} experimentName the name of the validation experiment
     * @returns {object|null} the result, or null if there is no such
     *          validation experiment
     */
    computeValidationSteadyState(experimentName) {
        return this._parseOrNull(this.Module.computeValidationSteadyState(experimentName));
    }

    /**
     * Returns the current fit of each validation experiment, as
     * {@link COPASI#getCurrentFit} does for the experiments.
     *
     * @param {boolean} [computeCurrentSolution=true] if true, the current
     *        parameter estimation values are applied to the model first
     * @returns {object[]} the current fit for each validation experiment;
     *          empty if no solution is available
     */
    getCurrentValidationFit(computeCurrentSolution = true) {
        return JSON.parse(this.Module.getCurrentValidationFit(computeCurrentSolution));
    }

    /**
     * Converts rows to a WASM DoubleVectorVector, calls fn with it and frees
     * it afterwards.
     * @private
     * @param {number[][]} data the rows
     * @param {function(object): *} fn called with the WASM rows
     * @returns {*} the result of fn
     */
    _withRows(data, fn) {
        var rows = new this.Module.DoubleVectorVector();
        try {
            data.forEach((row) => {
                var vector = new this.Module.DoubleVector();
                try {
                    row.forEach((value) => vector.push_back(value));
                    rows.push_back(vector);
                } finally {
                    vector.delete();
                }
            });
            return fn(rows);
        } finally {
            rows.delete();
        }
    }

    /**
     * Returns a JSON string: strings are passed through, other values are
     * stringified.
     * @private
     * @param {object|string} value
     * @returns {string}
     */
    _toJson(value) {
        return typeof value === 'string' ? value : JSON.stringify(value);
    }

    /**
     * Parses a JSON string, returning null for an empty string.
     * @private
     * @param {string} text the JSON text
     * @returns {object|null} the parsed value
     */
    _parseOrNull(text) {
        return text ? JSON.parse(text) : null;
    }


    /**
     * Converts the model to an irreversible form: each reversible reaction
     * is split into a forward and a backward reaction (`v1 (forward)`,
     * `v1 (backward)`). Like {@link COPASI#applyModelChanges} this is a
     * model change: {@link COPASI#reset} and {@link COPASI#resetAll} return
     * to the converted model with the initial values from before.
     * @returns {object} the irreversible model see loadModel, or an object with the error message
     */
    convertToIrreversible() {
        return JSON.parse(this.Module.convertToIrreversible());
    }

    /**
     * The indent level for the JSON output.
     * @type {number}
     */
    get indent() {
        return this.Module.getIndent();
    }
    set indent(value) {
        this.Module.setIndent(value);
    }

    /**
     * What compartment size, quantity unit and Avogadro changes preserve for
     * species: `"concentration"` (default) keeps their concentrations and
     * changes their particle numbers, `"particle_number"` the other way
     * round. Applies to {@link COPASI#applyModelChanges},
     * {@link COPASI#setValue} on a compartment, and the values
     * {@link COPASI#reset} and {@link COPASI#resetAll} return to. One setting
     * for the module; it survives model loads. Other values are ignored.
     * @type {"concentration"|"particle_number"}
     */
    get preserve() {
        return this.Module.getPreserve();
    }

    set preserve(value) {
        this.Module.setPreserve(value);
    }

}

// if module is defined, export the COPASI class
if (typeof module !== 'undefined') {
    module.exports = COPASI;
}

//export default COPASI;
//export {COPASI};