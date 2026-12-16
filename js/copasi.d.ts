export interface SimResult {
    num_variables: number;
    recorded_steps: number;
    titles: string[];
    columns?: number[][];
    status?: string;
}

export interface SimulationMatrix {
    rows: number;
    cols: number;
    data: Float64Array;
}

export interface SpeciesInfo {
    compartment: string;
    concentration: number;
    id: string;
    name: string;
    initial_concentration: number;
    initial_particle_number: number;
    particle_number: number;
    type: string;
    initial_expression: string;
    expression: string;
}

export interface CompartmentInfo {
    id: string;
    name: string;
    /** initial size */
    initial_size: number;
    /** current size (after a run: its end state) */
    size: number;
    type: string;
    initial_expression: string;
    expression: string;
}
export interface LocalParameterInfo {
    name: string;
    value: number;
}

/** @deprecated misspelled name of `LocalParameterInfo` */
export type LocalParamterInfo = LocalParameterInfo;

export interface ReactionInfo {
    id: string;
    name: string;
    reversible: boolean;
    scheme: string;
    /** current flux in concentration per time (after a run: its end state) */
    flux: number;
    /** current flux in particle numbers per time (after a run: its end state) */
    particle_flux: number;
    local_parameters: LocalParameterInfo[];
}

export interface ModelName
{
    name: string;
    notes: string;
    time_unit: string;
    volume_unit: string;
    quantity_unit: string;
    area_unit: string;
    length_unit: string;
    initial_time: number;
    avogadro: number;
}

export interface GlobalParamterInfo {   
    name: string;
    value: number;
    initial_value: number;
    id: string;
    type: string;
    initial_expression: string;
    expression: string;
}

export interface EventInfo {
    id: string;
    name: string;
    trigger: string;
    delay: string;
    priority: string;
    assignments: string;
}

export type ModelChangeOp = "update" | "create" | "delete";

export interface ModelChangeAssignment {
    target: string;
    expression: string;
}

export interface SpeciesChange {
    op?: ModelChangeOp;
    name?: string;
    id?: string;
    new_name?: string;
    new_id?: string;
    compartment?: string;
    initial_concentration?: number;
    initial_particle_number?: number;
    type?: string;
    initial_expression?: string;
    expression?: string;
}

export interface CompartmentChange {
    op?: ModelChangeOp;
    name?: string;
    id?: string;
    new_name?: string;
    new_id?: string;
    /** initial size */
    initial_size?: number;
    /** older name of `initial_size` (used when `initial_size` is not given) */
    size?: number;
    type?: string;
    initial_expression?: string;
    expression?: string;
}

export interface LocalParameterChange {
    name: string;
    value: number;
}

export interface ReactionChange {
    op?: ModelChangeOp;
    name?: string;
    id?: string;
    new_name?: string;
    new_id?: string;
    scheme?: string;
    reversible?: boolean;
    local_parameters?: LocalParameterChange[];
}

export interface ParameterChange {
    op?: ModelChangeOp;
    name?: string;
    id?: string;
    new_name?: string;
    new_id?: string;
    value?: number;
    initial_value?: number;
    type?: string;
    initial_expression?: string;
    expression?: string;
}

export interface EventChange {
    op?: ModelChangeOp;
    name?: string;
    id?: string;
    new_name?: string;
    new_id?: string;
    trigger?: string;
    delay?: string;
    priority?: string;
    assignments?: ModelChangeAssignment[] | string;
}

export interface ModelChanges {
    model?: Partial<ModelName> & { model_type?: string };
    species?: SpeciesChange[];
    compartments?: CompartmentChange[];
    reactions?: ReactionChange[];
    global_parameters?: ParameterChange[];
    events?: EventChange[];
}

export interface ModelInfo {
    species: SpeciesInfo[];
    compartments: CompartmentInfo[];
    reactions: ReactionInfo[];
    global_parameters: GlobalParamterInfo[];
    events: EventInfo[];
    model : ModelName;
    time: number;
    status: string;
    messages: string;
}

/**
 * Options of saveModel. `level` / `version` belong to the language of the
 * type (SBML, default L3V1; SED-ML, default L1V4); in a COMBINE archive they
 * are those of the SBML file. Keys that do not apply to the type are ignored.
 */
export interface SaveModelOptions {
    /** copasi (default), sbml, sedml or combine */
    type?: 'copasi' | 'sbml' | 'sedml' | 'combine';
    level?: number;
    version?: number;
    /** sedml: where the SBML model is (the model source), default "model.xml" */
    model_location?: string;
    /** combine: include the COPASI file (default true) */
    include_copasi?: boolean;
    /** combine: include the SBML file (default true) */
    include_sbml?: boolean;
    /** combine: include the experiment data files (default true) */
    include_data?: boolean;
    /** combine: include a SED-ML file (default false; needs include_sbml) */
    include_sedml?: boolean;
    /** combine: SED-ML level (default 1) */
    sedml_level?: number;
    /** combine: SED-ML version (default 4) */
    sedml_version?: number;
}

/**
 * A bound of an optimization / fit item: a number when finite, otherwise
 * "-inf", "inf", a percentage such as "-10%", or the CN of a model object.
 */
export type OptBound = number | string;

/** An optimization item or constraint, as used by optItems / optConstraints. */
export interface OptItem {
    name?: string;
    object_cn?: string;
    lower?: OptBound | null;
    upper?: OptBound | null;
    /** display name of the object referenced by `lower`; resolved to a CN when `lower` is not given */
    lower_name?: string;
    /** display name of the object referenced by `upper`; resolved to a CN when `upper` is not given */
    upper_name?: string;
    /** not present for constraints */
    start?: number;
}

/** A fit item or constraint, as used by fitItems / fitConstraints. */
export interface FitItem extends OptItem {
    /** names of the experiments the item applies to (empty: all) */
    affected?: string[];
    /** names of the validation experiments the item applies to (empty: all) */
    affected_validation?: string[];
}

/** Result of computeFitTrajectory / computeFitSteadyState. */
export interface ValidationSettings {
    /** 0 to 1 */
    weight: number;
    /** validation failures after which the fit stops */
    threshold: number;
}

/** Result of getLyapunovResults(). */
export interface LyapunovResult {
    status: "success" | "error";
    /** The calculated exponents, largest first (on success). */
    exponents?: number[];
    /** Sum of the exponents (on success). */
    sum?: number;
    /** Average divergence; present only when it was requested. */
    divergence?: number;
    /** Error messages (on error). */
    messages?: string;
}

/** Settings of the sensitivities task. */
export interface SensitivitySettings {
    update_model: boolean;
    scheduled: boolean;
    method: { name: string; "Delta factor"?: number; "Delta minimum"?: number; [key: string]: unknown };
    /** "Evaluation", "Steady State", "Time Series", "Parameter Estimation", "Optimization", "Cross Section" (also "Steady-State", "Time-Course") */
    sub_task: string;
    /** object list name, CN, or display name of a single object */
    effect: string;
    cause: string;
    /** "Not Set" when there is none */
    secondary_cause: string;
}

/** Names accepted by setSensitivitySettings() for a sub_task, from getSensitivityOptions(). */
export interface SensitivityOptions {
    sub_task: string;
    sub_tasks: string[];
    /** object list names; "Single Object" stands for a CN or display name */
    effects: string[];
    /** also valid for secondary_cause; includes "Not Set" */
    causes: string[];
}

/** An annotated array of any number of dimensions. */
export interface SensitivityArray {
    /** one per effect / cause / secondary cause with more than one element */
    dimensions: { description: string; names: string[] }[];
    /** nested once per dimension; a number when there is none */
    values: SensitivityValues;
}
export type SensitivityValues = number | SensitivityValues[];

/** Result of getSensitivityResults(). */
export interface SensitivityResult {
    status: "success" | "error";
    scaled?: SensitivityArray;
    unscaled?: SensitivityArray;
    /** 2-norm over the effects; only when the effect is a list */
    summarized?: SensitivityArray;
    /** error messages ("no results" before a run) */
    messages?: string;
}

/** An elementary flux mode, as returned by getElementaryFluxModes(). */
export interface FluxMode {
    index: number;
    /** one "<coefficient> * <reaction>" string per reaction; coefficients rounded to integers */
    reaction_name: string[];
    reversible: boolean;
    /** net conversion, e.g. "B -> D" */
    net_reaction: string;
    /** species balanced by the mode, comma-separated, e.g. "Y, X" */
    internal_species: string;
    /** the reactions of reaction_name with exact coefficients */
    reactions: { name: string; coefficient: number }[];
}

/** A scan item, as used by getScanSettings / setScanSettings. */
export interface ScanItem {
    /** default "scan"; "parameter_set" when parameter_sets is given */
    type?: "scan" | "repeat" | "random" | "parameter_set";
    /** intervals (scan: num_steps + 1 values) or repeats; set from parameter_sets for parameter_set */
    num_steps?: number;
    /** display name of the object (e.g. "Values[k].InitialValue", "[S]_0"); tried before cn */
    item?: string;
    /** CN of the object; used when item does not resolve */
    cn?: string;
    /** alias of item (input only) */
    name?: string;
    /** alias of cn (input only) */
    object_cn?: string;
    /** scan: range; random: uniform bounds, normal mean/sd, poisson mean, gamma shape/scale */
    min?: number;
    max?: number;
    log?: boolean;
    /** scan: explicit values (giving them turns use_values on); a string as COPASI stores it is accepted */
    values?: number[] | string;
    use_values?: boolean;
    distribution?: "uniform" | "normal" | "poisson" | "gamma";
    /** parameter_set: names of the model's parameter sets */
    parameter_sets?: string[];
}

/** Settings of the parameter scan task. */
export interface ScanSettings {
    update_model: boolean;
    scheduled: boolean;
    /** task name, e.g. "Steady-State" or "Time-Course" */
    subtask: string;
    /** COPASI's older flag; output_specification wins when both are given */
    output_during_subtask: boolean;
    /** when the subtask writes output; empty: one row per subtask run. A changed subtask without it gets ["During"] for Time-Course / Cross Section, [] otherwise */
    output_specification: Array<"Before" | "During" | "After"> | string;
    continue_from_current_state: boolean;
    continue_on_error: boolean;
    scan_items: ScanItem[];
}

/** Result of runScan(). */
export interface ScanResult {
    status: "success" | "error";
    num_variables?: number;
    recorded_steps?: number;
    titles?: string[];
    /** row index where each block starts (a new block after each subtask run that writes output) */
    run_starts?: number[];
    columns?: number[][];
    /** error messages, or messages of failed subtask runs on success */
    messages?: string;
}

/** A conserved moiety, as returned by getMoieties(). */
export interface Moiety {
    /** Display name of the dependent species. */
    dependent_species: string;
    /** Total from the initial values, in the model's quantity unit. */
    total_amount: number;
    /** Total in particles. */
    total_number: number;
    /** The model's quantity unit, e.g. "µmol". */
    unit: string;
    /** The conservation relation, e.g. "A + B - 2*C". */
    expression: string;
}

export interface FitExperimentResult {
    name: string;
    type: string;
    exp_data: number[][];
    dependent_cn: string[];
    simulated_data: number[][];
    [key: string]: unknown;
}

export default class COPASI {
    constructor(module: any);

    /** Time course method names. */
    readonly TC: {
        readonly LSODA: 'Deterministic (LSODA)';
        readonly RADAU5: 'Deterministic (RADAU5)';
        readonly DIRECT_METHOD: 'Stochastic (Direct method)';
        readonly GIBSON_BRUCK: 'Stochastic (Gibson + Bruck)';
        readonly TAULEAP: 'Stochastic (τ-Leap)';
    };

    /** Task names. */
    readonly TaskNames: {
        readonly TimeCourse: 'Time-Course';
        readonly SteadyState: 'Steady-State';
        readonly MetabolicControlAnalysis: 'Metabolic Control Analysis';
        readonly LinearNoiseApproximation: 'Linear Noise Approximation';
        readonly ParameterEstimation: 'Parameter Estimation';
        readonly Optimization: 'Optimization';
        readonly LyapunovExponents: 'Lyapunov Exponents';
        readonly Scan: 'Scan';
        readonly ElementaryFluxModes: 'Elementary Flux Modes';
        readonly Sensitivities: 'Sensitivities';
    };

    readonly Module: any;

    initCps(): number;
    destroy(): void;
    getVersion(): string;
    getMessages(start?: number, filter?: string): string;
    clearMessages(): void;

    reset(): void;
    resetAll(): void;
    /**
     * Makes the current state the initial state (the model's initial time is
     * kept). Afterwards reset() returns to it; resetAll() still returns to the
     * model as loaded or last changed by applyModelChanges.
     */
    updateInitialState(): void;
    /** Makes the initial state the current state; the opposite of updateInitialState(). */
    applyInitialState(): void;
    readonly version: string;
    autoUpdateModel: boolean;
    _vectorToArray(v: any): any[];
    loadExample(path: string) : ModelInfo;
    loadModel(modelCode: string): ModelInfo;
    newModel(): ModelInfo;
    loadCombineArchive(pathOrBytes: string | Uint8Array | ArrayBuffer): ModelInfo;
    saveModel(options: SaveModelOptions & { type: 'combine' }): Uint8Array;
    saveModel(options?: SaveModelOptions & { type?: 'copasi' | 'sbml' | 'sedml' }): string;
    applyModelChanges(changes: ModelChanges | string): ModelInfo;
    selectionList: string[];
    readonly selectedValues: number[];
    resetSelectionList(): void;
    readonly modelInfo: ModelInfo;
    simulate(includeData?: boolean) : object;
    simulate2D() : number[][];
    /**
     * Simulates from startTime to endTime with numPoints points. Continues from
     * the current state labelled as startTime and integrates endTime - startTime;
     * never resets and never integrates up to startTime (call reset() first).
     */
    simulateEx(startTime : number, endTime : number, numPoints : number, includeData?: boolean) : SimResult;
    /** Like simulateEx, returning rows of values. */
    simulateEx2D(startTime : number, endTime : number, numPoints : number) : number[][];
    simulateYaml(yamlProcessingOptions : string|object, includeData?: boolean) : SimResult;
    simulateYaml2D(yamlProcessingOptions : string|object) : number[][];
    /**
     * Advances the model by one step: continues from the current state labelled
     * as startTime and integrates stepSize; never resets (call reset() first).
     * Returns startTime + stepSize, or NaN on error. Leaves the time course
     * settings unchanged.
     */
    oneStep(startTime: number, stepSize: number): number;
    get timeCourseSettings(): object;
    set timeCourseSettings(value: object | string);
    readonly simulationMatrix: SimulationMatrix;
    getValue(nameOrId: string): number;
    setValue(nameOrId: string, value: number): void;
    readonly floatingSpeciesConcentrations : number[];
    readonly ratesOfChange : number[];
    readonly floatingSpeciesNames : string[];
    readonly floatingSpeciesIds : string[];
    readonly boundarySpeciesConcentrations : number[];
    readonly boundarySpeciesNames : string[];
    readonly boundarySpeciesIds : string[];
    readonly reactionNames : string[];
    readonly reactionIds : string[];
    readonly reactionRates : number[];
    readonly compartmentNames : string[];
    readonly compartmentIds : string[];
    readonly compartmentSizes : number[];
    readonly globalParameterNames : string[];
    readonly globalParameterIds : string[];
    readonly globalParameterValues : number[];
    readonly localParameterNames : string[];
    readonly localParameterValues : number[];
    readonly jacobian: object;
    readonly jacobian2D: number[][];
    readonly eigenValues2D: number[][];
    readonly reducedJacobian: object;
    readonly reducedJacobian2D: number[][];
    readonly eigenValuesReduced2D: number[][];

    readonly stoichiometryMatrix: object;
	readonly reducedStoichiometryMatrix: object;
    readonly linkMatrix: object;

    /**
     * Settings of the optimization task. The setter takes the getter's format
     * (or a part of it: missing keys are unchanged; items and constraints
     * replace the lists). The objective may use display names in braces
     * ("{Values[k].InitialValue}", "{TaskList[Linear Noise Approximation].Covariance matrix[P][P]}"),
     * CNs in angle brackets ("<CN=Root,...>") or both. Invalid settings change
     * nothing; the reason is in getMessages().
     */
    get optSettings(): object;
    set optSettings(value: object | string);
    readonly fitSettings: object;

    readonly simulationResults: object;
    
    getFluxControlCoefficients(scaled: boolean): object;
    getFluxControlCoefficients2D(scaled: boolean): number[][];
    getConcentrationControlCoefficients(scaled: boolean): object;
    getConcentrationControlCoefficients2D(scaled: boolean): number[][];
    getElasticities(scaled: boolean): object;
    getElasticities2D(scaled: boolean): number[][];

    setMethod(taskName: string, methodName: string): boolean;
    getAvailableMethods(taskName: string): string[];
    steadyState(stabilityAnalysis?: boolean, updateModel?: boolean): number;
    computeMca(performSteadyState?: boolean, updateModel?: boolean): boolean;
    getSteadyStateProtocol(): string;
    getSteadyStateStatus(): string;
    getStabilityAnalysis(): string;
    /** For Optimization, MCA, LNA, Scan and Sensitivities: the output of their own getters. */
    getTaskSettings(taskName: string): object;
    /** Optimization, MCA, LNA, Scan and Sensitivities use their own setters; an invalid method name fails without changes. */
    setTaskSettings(taskName: string, settings: object | string): boolean;
    getLNAResults(scaled?: boolean): object;
    runLNA(useInitialValues?: boolean): boolean;
    runLyapunov(useInitialValues?: boolean): boolean;
    getLyapunovResults(): LyapunovResult;
    /** Conserved moieties of the model; no task is run. */
    getMoieties(): Moiety[];

    /** Settings of the sensitivities task (same as getTaskSettings('Sensitivities')). */
    getSensitivitySettings(): SensitivitySettings;
    /** Changes only the keys given; on failure nothing changes (reason in getMessages()). */
    setSensitivitySettings(settings: Partial<SensitivitySettings> | string): boolean;
    /** Valid sub_task, effect and cause names for a sub_task (default: the current one); {} for an unknown sub_task. */
    getSensitivityOptions(subTask?: string | null): SensitivityOptions | Record<string, never>;
    runSensitivities(useInitialValues?: boolean): boolean;
    getSensitivityResults(): SensitivityResult;
    getScaledSensitivities(runFirst?: boolean): SensitivityArray | null;
    getUnscaledSensitivities(runFirst?: boolean): SensitivityArray | null;
    /** null when the effect is a single object */
    getSummarizedSensitivities(runFirst?: boolean): SensitivityArray | null;

    /** Runs the Elementary Flux Modes task; empty on error (reason in getMessages()). */
    getElementaryFluxModes(): FluxMode[];

    /** Settings of the parameter scan task (same as getTaskSettings('Scan')). */
    getScanSettings(): ScanSettings;
    /** Changes only the keys given; scan_items replaces all items. On failure nothing changes. */
    setScanSettings(settings: Partial<ScanSettings> | string): boolean;
    getScanItems(): ScanItem[];
    setScanItems(items: ScanItem[] | string): boolean;
    addScanItem(item: ScanItem | string): boolean;
    /** Runs the scan, recording output (default: the selection list); settings are applied first. */
    runScan(output?: string[] | null, settings?: Partial<ScanSettings> | string | null): ScanResult;

    runOptimization(useInitialValues?: boolean): boolean;
    get optItems(): OptItem[];
    set optItems(value: OptItem[] | string);
    get optConstraints(): OptItem[];
    set optConstraints(value: OptItem[] | string);
    readonly optSolution: object;
    readonly optStatistic: object;

    runParameterEstimation(useInitialValues?: boolean): boolean;
    readonly correlationMatrix: object;
    readonly fischerInformationMatrix: object;
    indent: number;
    preserve: "concentration" | "particle_number";
    readonly fitSolution: object;
    get fitItems(): FitItem[];
    set fitItems(value: FitItem[] | string);
    get fitConstraints(): FitItem[];
    set fitConstraints(value: FitItem[] | string);
    readonly fitStatistic: object;

    runTask(taskName: string, useInitialValues?: boolean): boolean;


    readonly experimentNames: string[];
    readonly experimentDefinitions: object;
    
    /** empty if no solution is available (computeCurrentSolution false and no fit yet) */
    getCurrentFit(computeCurrentSolution?: boolean): FitExperimentResult[];
    computeCurrentFitSolution(): boolean;
    /** null if the experiment does not exist or could not be simulated */
    computeFitTrajectory(experimentName: string): FitExperimentResult | null;
    /** null if the experiment does not exist or could not be computed */
    computeFitSteadyState(experimentName: string): FitExperimentResult | null;

    setExperimentDefinition(experimentName: string, experimentDefinition: object | string): boolean;
    getExperimentDefinition(experimentName: string): object;
    setExperimentFilename(experimentName: string, experimentFilename: string): boolean;
    /** rows of time (time course only), dependent and (optionally) independent values */
    getExperimentData(experimentName: string, includeIndependent?: boolean): number[][];
    /** rows in the column layout of the experiment's mapping; writes fileName */
    setExperimentData(experimentName: string, fileName: string, data: number[][]): boolean;

    /** validation experiments (the cross validation set): the experiment API above */
    readonly validationNames: string[];
    readonly validationDefinitions: object[];
    /** experiment definition plus weight and threshold of the validation set; null if unknown */
    getValidationDefinition(experimentName: string): object | null;
    setValidationDefinition(experimentName: string, definition: object | string): boolean;
    setValidationFilename(experimentName: string, fileName: string): boolean;
    getValidationData(experimentName: string, includeIndependent?: boolean): number[][];
    setValidationData(experimentName: string, fileName: string, data: number[][]): boolean;
    readonly validationSettings: ValidationSettings;
    setValidationSettings(settings: Partial<ValidationSettings> | string): boolean;
    computeValidationTrajectory(experimentName: string): FitExperimentResult | null;
    computeValidationSteadyState(experimentName: string): FitExperimentResult | null;
    /** empty if no solution is available (computeCurrentSolution false and no fit yet) */
    getCurrentValidationFit(computeCurrentSolution?: boolean): FitExperimentResult[];

    convertToIrreversible(): object;

    get mcaSettings(): object;
    set mcaSettings(value: object | string);
    readonly mcaProtocol: string;

    get lnaSettings(): object;
    set lnaSettings(value: object | string);
}

export {COPASI};