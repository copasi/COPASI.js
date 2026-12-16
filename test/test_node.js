const test = require('node:test');
const assert = require('node:assert/strict');
const path = require('node:path');
const fs = require('node:fs');

const createApi = require('./copasijs.js');
const COPASI = require('./copasi.js');

const inputModelPath = process.argv[2];
// Tests on large models (NF-kappaB, covid) take longer and are off in CI;
// dev/em-test.sh turns them on.
const LARGE_MODELS = process.env.COPASIJS_TEST_LARGE_MODELS === '1';
const largeModelsOnly = LARGE_MODELS ? false : 'large model; set COPASIJS_TEST_LARGE_MODELS=1 to run';
const himmelblauPath = path.resolve(__dirname, '../example_files/HimmelblauFunction.cps');
const yeastPath = path.resolve(__dirname, '../example_files/YeastGlycolysis.gps');

let modulePromise = null;

function getModule() {
    if (!modulePromise) {
        modulePromise = createApi();
    }

    return modulePromise;
}

function createInstance(Module) {
    const instance = new COPASI(Module);
    console.log('Using COPASI: ', instance.version);
    return instance;
}

function loadInputModel() {
    assert.ok(inputModelPath, 'Expected model path in process.argv[2]');
    return fs.readFileSync(inputModelPath, 'utf8');
}

test('loads model from string twice and simulates each run', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);
    const data = loadInputModel();

    console.log(instance.loadModel(data));
    console.log(instance.simulateEx(0, 10, 11));

    console.log(instance.loadModel(data));
    console.log(instance.simulateEx(0, 10, 11));
    
    // cleanup
    instance.destroy();
});

test('runs time course and steady state with jacobian outputs', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);
    const data = loadInputModel();

    console.log(instance.loadModel(data));

    console.log(instance.getTaskSettings(instance.TaskNames.TimeCourse));
    console.log(instance.simulateEx(0, 10, 11));

    console.log(instance.getTaskSettings(instance.TaskNames.SteadyState));
    console.log(instance.steadyState());

    console.log(instance.jacobian);
    console.log(instance.jacobian2D);
    console.log(instance.eigenValues2D);
    console.log(instance.reducedJacobian);
    console.log(instance.reducedJacobian2D);
    console.log(instance.eigenValuesReduced2D);

    // cleanup
    instance.destroy();
});

test('runs MCA, control coefficients, and LNA', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);
    const data = loadInputModel();

    console.log(instance.loadModel(data));

    const selection = instance.selectionList;
    selection.push('EE(J0,S1)');

    console.log(selection);
    instance.selectionList = selection;

    const result = instance.simulateEx(0, 10, 11);
    console.log(result);

    instance.computeMca(true);
    console.log(instance.getTaskSettings(instance.TaskNames.MetabolicControlAnalysis));

    console.log('Flux control coefficients: ');
    console.log(instance.getFluxControlCoefficients(true));
    console.log(instance.getFluxControlCoefficients(false));

    console.log('Concentration control coefficients: ');
    console.log(instance.getConcentrationControlCoefficients(true));
    console.log(instance.getConcentrationControlCoefficients(false));

    console.log('Elasticities: ');
    console.log(instance.getElasticities(true));
    console.log(instance.getElasticities(false));

    console.log('Running LNA: ');
    console.log(instance.getTaskSettings(instance.TaskNames.LinearNoiseApproximation));
    console.log(instance.runLNA(true));
    const scaledResults = instance.getLNAResults(true);
    console.log('Scaled results: ');
    console.log(scaledResults);
    console.log('Covariance matrix: ');
    console.log(scaledResults.covariance_matrix);
    console.log('Reduced covariance matrix: ');
    console.log(scaledResults.reduced_covariance_matrix);
    console.log('Reduced b matrix: ');
    console.log(scaledResults.reduced_b_matrix);

    console.log(instance.getTaskSettings('Optimization'));
    console.log(instance.getTaskSettings('Parameter Estimation'));

    instance.reset();

    // cleanup
    instance.destroy();
});

test('runs optimization for Himmelblau example', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);
    const data = fs.readFileSync(himmelblauPath, 'utf8');

    console.log(instance.loadModel(data));

    console.log('Optimization settings: ');
    console.log(instance.getTaskSettings('Optimization'));

    instance.setTaskSettings('Optimization', {
        problem: {
            'Randomize Start Values': false,
        },
        method: {
            name: 'Levenberg - Marquardt',
            'Iteration Limit': 200,
            Tolerance: 1e-6,
        },
    });

    console.log('Running Optimization: ');
    const ok = instance.Module.runOptimization(true);
    console.log(ok);
    assert.ok(ok);

    const solution = JSON.parse(instance.Module.getOptSolution());
    console.log('Opt solution: ');
    console.log(solution);

    const statistic = JSON.parse(instance.Module.getOptStatistic());
    console.log('Opt statistic: ');
    console.log(statistic);

    // cleanup
    instance.destroy();
});

test('optSettings setter round trip, method switch and objective', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);
    instance.loadModel(fs.readFileSync(himmelblauPath, 'utf8'));

    const before = instance.optSettings;
    assert.equal(before.objective, '{Values[Himmelblau function].InitialValue}');
    instance.optSettings = before;
    assert.deepEqual(instance.optSettings, before);

    instance.optSettings = {
        method: { name: 'Particle Swarm', 'Iteration Limit': 50 },
        objective: '({Values[x1].InitialValue}-1)^2+({Values[x2].InitialValue}-2)^2',
    };
    const after = instance.optSettings;
    assert.equal(after.method.name, 'Particle Swarm');
    assert.equal(after.method['Iteration Limit'], 50);
    assert.equal(after.objective, '({Values[x1].InitialValue}-1)^2+({Values[x2].InitialValue}-2)^2');

    // one evaluation at the start values shows that the objective is set up
    instance.optSettings = {
        method: { name: 'Current Solution Statistics' },
        problem: { 'Randomize Start Values': false },
    };
    assert.ok(instance.Module.runOptimization(true));
    const [x1, x2] = after.items.map((item) => item.start);
    const obj = JSON.parse(instance.Module.getOptStatistic()).obj;
    assert.ok(Math.abs(obj - ((x1 - 1) ** 2 + (x2 - 2) ** 2)) < 1e-6 * Math.max(1, obj));

    // invalid settings change nothing and report why
    const valid = instance.optSettings;
    instance.optSettings = { method: { name: 'Particle Swarm' }, objective: '{Values[nope]}' };
    assert.deepEqual(instance.optSettings, valid);

    // the generic task settings use the same functions
    assert.deepEqual(instance.getTaskSettings('Optimization'), instance.optSettings);
    assert.ok(instance.setTaskSettings('Optimization', { objective: '{Values[x1].InitialValue}*2' }));
    assert.equal(instance.optSettings.objective, '{Values[x1].InitialValue}*2');
    const timeCourse = instance.getTaskSettings('Time-Course');
    assert.equal(instance.setTaskSettings('Time-Course', { method: { name: 'Particle Swarm' } }), false);
    assert.deepEqual(instance.getTaskSettings('Time-Course'), timeCourse);
    assert.match(instance.getMessages(), /Values\[nope\]/);

    instance.destroy();
});

test('runs parameter estimation for LM-test1 example', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);

    console.log(instance.loadExample('/LM-test1.cps'));

    console.log('Parameter Estimation settings: ');
    console.log(instance.getTaskSettings('Parameter Estimation'));

    console.log('Running Parameter Estimation: ');
    const ok = instance.Module.runParameterEstimation(true);
    console.log(ok);
    assert.ok(ok);

    const solution = JSON.parse(instance.Module.getFitSolution());
    console.log('Fit solution: ');
    console.log(solution);

    const statistic = JSON.parse(instance.Module.getFitStatistic());
    console.log('Fit statistic: ');
    console.log(statistic);

    
    // experiments
    console.log(instance.experimentNames);
    console.log(instance.experimentDefinitions);
    console.log(instance.getCurrentFit());


    // cleanup
    instance.destroy();
});

test('fit helpers and experiment data for LM-test1 example', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);

    const info = instance.loadExample('/LM-test1.cps');
    assert.equal(info.status, 'success');

    const names = instance.experimentNames;
    assert.ok(names.length > 0);
    const name = names[0];

    // fit helpers
    assert.equal(instance.computeCurrentFitSolution(), true);
    const trajectory = instance.computeFitTrajectory(name);
    assert.ok(trajectory);
    assert.equal(trajectory.name, name);
    assert.ok(trajectory.simulated_data.length > 0);
    assert.equal(instance.computeFitTrajectory('does-not-exist'), null);
    assert.equal(instance.computeFitSteadyState('does-not-exist'), null);

    // experiment data: rows of time, dependent, independent
    const data = instance.getExperimentData(name);
    assert.equal(data.length, 100);
    assert.equal(data[0].length, 3);
    assert.equal(instance.getExperimentData(name, false)[0].length, 2);
    assert.deepEqual(instance.getExperimentData('does-not-exist'), []);

    // setExperimentData expects the file layout given by the mapping
    const mapping = instance.getExperimentDefinition(name).mapping;
    const column = (role) => mapping.findIndex((entry) => entry.role === role);
    const [time, dependent, independent] = [column('Time'), column('dependent'), column('independent')];
    assert.ok(time >= 0 && dependent >= 0 && independent >= 0);

    const expected = data.slice(0, 10).map((row) => row.slice());
    expected[3][1] = 0.12345678901234567;
    const fileRows = expected.map((row) => {
        const fileRow = new Array(mapping.length).fill(0);
        fileRow[time] = row[0];
        fileRow[dependent] = row[1];
        fileRow[independent] = row[2];
        return fileRow;
    });

    assert.equal(instance.setExperimentData(name, '/set-experiment-data.txt', fileRows), true);
    assert.deepEqual(instance.getExperimentData(name), expected);
    assert.equal(instance.setExperimentData(name, '/set-experiment-data.txt', []), false);

    // cleanup
    instance.destroy();
});

test('saveModel formats and loading a COMBINE archive from bytes', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);

    assert.equal(instance.loadExample('/LM-test1.cps').status, 'success');
    const names = instance.experimentNames;
    const species = instance.floatingSpeciesNames;

    // text formats are strings and load again
    const cps = instance.saveModel();
    assert.equal(typeof cps, 'string');
    assert.ok(cps.includes('<COPASI'));
    const sbml = instance.saveModel({ type: 'sbml', level: 2, version: 4 });
    assert.equal(typeof sbml, 'string');
    assert.match(sbml, /level="2"/);
    const sedml = instance.saveModel({ type: 'sedml', model_location: 'm.xml' });
    assert.match(sedml, /source="m\.xml"/);

    // invalid options throw with the reason
    assert.throws(() => instance.saveModel({ type: 'pdf' }), /Unknown type/);
    assert.throws(() => instance.saveModel({ type: 'sbml', level: 3, version: 3 }), /saveModel/);

    // data edited in the browser (written to the module's file system) goes
    // into the archive and comes back from the bytes
    const name = names[0];
    const mapping = instance.getExperimentDefinition(name).mapping;
    const rows = instance.getExperimentData(name).slice(0, 10);
    const column = (role) => mapping.findIndex((entry) => entry.role === role);
    const fileRows = rows.map((row) => {
        const fileRow = new Array(mapping.length).fill(0);
        fileRow[column('Time')] = row[0];
        fileRow[column('dependent')] = row[1];
        fileRow[column('independent')] = row[2];
        return fileRow;
    });
    assert.equal(instance.setExperimentData(name, '/save-model-data.txt', fileRows), true);
    // COPASI orders experiments by data file when it loads an archive, so
    // compare by name
    const sorted = [...names].sort();
    const dataByName = () => Object.fromEntries(sorted.map((n) => [n, instance.getExperimentData(n)]));
    const data = dataByName();

    const archive = instance.saveModel({ type: 'combine' });
    assert.ok(archive instanceof Uint8Array);
    assert.deepEqual(Array.from(archive.slice(0, 4)), [0x50, 0x4b, 0x03, 0x04]);

    assert.equal(instance.loadModel(sbml).status, 'success');
    assert.equal(instance.floatingSpeciesNames.length, species.length);

    // Uint8Array and ArrayBuffer both load
    for (const bytes of [archive, archive.slice().buffer]) {
        const info = instance.loadCombineArchive(bytes);
        assert.equal(info.status, 'success', info.messages);
        assert.deepEqual([...instance.experimentNames].sort(), sorted);
        assert.deepEqual(dataByName(), data);
    }
    assert.equal(instance.setMethod('Parameter Estimation', 'Current Solution Statistics'), true);
    assert.equal(instance.runParameterEstimation(), true);

    // written to a file, the archive loads by path as well
    const file = '/save-model.omex';
    Module.FS.writeFile(file, archive);
    assert.equal(instance.loadCombineArchive(file).status, 'success');
    assert.deepEqual([...instance.experimentNames].sort(), sorted);

    // no temporary archive is left behind
    assert.deepEqual(Module.FS.readdir('/tmp').filter((f) => f.startsWith('copasijs-')), []);

    assert.equal(instance.loadCombineArchive(new Uint8Array([1, 2, 3])).status, 'error');

    // cleanup
    instance.destroy();
});

test('validation data for LM-test1-validation example', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);

    // LM-test1-validation.cps is LM-test1.cps with Experiment_4 moved from
    // the experiments into the validation set
    assert.equal(instance.loadExample('/LM-test1.cps').status, 'success');
    const experiment4 = instance.getExperimentData('Experiment_4');
    assert.equal(experiment4.length, 100);
    assert.deepEqual(instance.validationNames, []);
    assert.deepEqual(instance.validationDefinitions, []);

    assert.equal(instance.loadExample('/LM-test1-validation.cps').status, 'success');
    const name = 'Experiment_4';

    // no fit yet: no solution
    assert.deepEqual(instance.getCurrentFit(false), []);
    assert.deepEqual(instance.getCurrentValidationFit(false), []);

    // names, definitions, settings
    assert.deepEqual(instance.validationNames, [name]);
    assert.equal(instance.experimentNames.length, 4);
    const definition = instance.getValidationDefinition(name);
    assert.equal(definition.first_row, 405);
    assert.equal(definition.last_row, 504);
    assert.equal(definition.weight, 1);
    assert.equal(definition.threshold, 5);
    assert.deepEqual(instance.validationDefinitions, [definition]);
    assert.equal(instance.getValidationDefinition('Experiment'), null);
    assert.deepEqual(instance.validationSettings, { weight: 1, threshold: 5 });
    assert.equal(instance.setValidationSettings({ weight: 0.25 }), true);
    assert.equal(instance.setValidationSettings('{"threshold": 7}'), true);
    assert.deepEqual(instance.validationSettings, { weight: 0.25, threshold: 7 });
    assert.equal(instance.setValidationSettings({ weight: 2 }), false);

    // data, and a round trip in the file layout of the mapping
    assert.deepEqual(instance.getValidationData(name), experiment4);
    assert.equal(instance.getValidationData(name, false)[0].length, 2);
    assert.deepEqual(instance.getValidationData('Experiment'), []);
    const mapping = definition.mapping;
    const column = (role) => mapping.findIndex((entry) => entry.role === role);
    const [time, dependent, independent] = [column('Time'), column('dependent'), column('independent')];
    const expected = experiment4.slice(0, 10).map((row) => row.slice());
    expected[3][1] = 0.12345678901234567;
    const fileRows = expected.map((row) => {
        const fileRow = new Array(mapping.length).fill(0);
        fileRow[time] = row[0];
        fileRow[dependent] = row[1];
        fileRow[independent] = row[2];
        return fileRow;
    });
    assert.equal(instance.setValidationData(name, '/set-validation-data.txt', fileRows), true);
    assert.deepEqual(instance.getValidationData(name), expected);
    assert.equal(instance.setValidationData(name, '/set-validation-data.txt', []), false);

    // back to the original rows of the data file, through the definition
    const restored = { ...instance.getValidationDefinition(name), first_row: 405, last_row: 504, weight: 0.5 };
    // the 10-row file is still in use: the definition is set, reading fails
    assert.equal(instance.setValidationDefinition(name, restored), false);
    assert.equal(instance.getValidationDefinition(name).first_row, 405);
    assert.equal(instance.setValidationFilename(name, '/mmspect3.txt'), true);
    assert.deepEqual(instance.getValidationData(name), experiment4);
    assert.equal(instance.validationSettings.weight, 0.5);

    // fit of the validation experiment
    assert.equal(instance.computeCurrentFitSolution(), true);
    const trajectory = instance.computeValidationTrajectory(name);
    assert.equal(trajectory.name, name);
    assert.deepEqual(trajectory.exp_data, instance.getValidationData(name, false));
    assert.equal(trajectory.simulated_data.length, 100);
    assert.equal(instance.computeValidationTrajectory('Experiment'), null);
    assert.equal(instance.computeValidationSteadyState('does-not-exist'), null);
    assert.equal(instance.computeFitTrajectory(name), null);

    assert.equal(instance.runParameterEstimation(true), true);
    for (const fit of [instance.getCurrentValidationFit(false), instance.getCurrentValidationFit(true)]) {
        assert.equal(fit.length, 1);
        assert.equal(fit[0].name, name);
        assert.equal(fit[0].simulated_data.length, fit[0].exp_data.length);
    }
    assert.equal(instance.getCurrentFit(false).length, 4);

    instance.destroy();
});

test('reset and resetAll after applyModelChanges', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);

    // a model built in code: reset returns to the created initial values
    instance.newModel();
    const built = instance.applyModelChanges({
        compartments: [{ op: 'create', name: 'cell', size: 1 }],
        species: [
            { op: 'create', name: 'X0', compartment: 'cell', initial_concentration: 10, type: 'fixed' },
            { op: 'create', name: 'S1', compartment: 'cell', initial_concentration: 0 },
        ],
        reactions: [
            { op: 'create', name: 'v1', scheme: 'X0 = S1', local_parameters: [{ name: 'k1', value: 1 }, { name: 'k2', value: 0.5 }] },
        ],
    });
    assert.equal(built.status, 'success');
    assert.ok(instance.simulateEx2D(0, 10, 2)[1][1] > 1);
    instance.reset();
    assert.equal(instance.simulateEx2D(0, 10, 2)[0][1], 0);

    // a local parameter keeps a setValue through a run and reset, not resetAll
    instance.setValue('(v1).k1', 2);
    instance.simulateEx2D(0, 10, 2);
    assert.equal(instance.getValue('(v1).k1'), 2);
    instance.reset();
    assert.equal(instance.getValue('(v1).k1'), 2);
    instance.resetAll();
    assert.equal(instance.getValue('(v1).k1'), 1);

    // convertToIrreversible is a model change: reset still returns to the initial values
    instance.simulateEx2D(0, 10, 2);
    assert.equal(instance.convertToIrreversible().status, 'success');
    instance.reset();
    assert.equal(instance.simulateEx2D(0, 10, 2)[0][1], 0);

    // a loaded model: a changed initial value is the new reference, also after a run
    const data = fs.readFileSync(path.resolve(__dirname, '../example_files/brusselator.cps'), 'utf8');
    assert.equal(instance.loadModel(data).status, 'success');
    instance.simulateEx2D(0, 5, 2);
    assert.equal(instance.applyModelChanges({ species: [{ name: 'X', initial_concentration: 1 }] }).status, 'success');
    assert.equal(instance.simulateEx2D(0, 5, 2)[0][1], 1);
    instance.reset();
    assert.equal(instance.getValue('X'), 1);
    instance.simulateEx2D(0, 5, 2);
    instance.resetAll();
    assert.equal(instance.getValue('X'), 1);

    instance.destroy();
});

test('model info sizes and fluxes; updateInitialState and applyInitialState', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);
    const data = fs.readFileSync(path.resolve(__dirname, '../example_files/brusselator.cps'), 'utf8');
    const loaded = instance.loadModel(data);
    assert.equal(loaded.status, 'success');
    const compartment = loaded.compartments[0];
    assert.equal(typeof compartment.initial_size, 'number');
    assert.equal(typeof compartment.size, 'number');

    // "initial_size" sets the initial size ("size" still works too)
    const changed = instance.applyModelChanges({ compartments: [{ name: compartment.name, initial_size: 2.5 }] });
    assert.equal(changed.status, 'success');
    assert.equal(changed.compartments[0].initial_size, 2.5);

    // after a run the fluxes are those of the end state
    instance.simulateEx(0, 10, 11);
    const reactions = instance.modelInfo.reactions;
    assert.ok(reactions.length > 0);
    for (const reaction of reactions) {
        assert.equal(typeof reaction.flux, 'number');
        assert.equal(typeof reaction.particle_flux, 'number');
        assert.ok(Math.abs(reaction.flux - instance.getValue(reaction.name)) <= 1e-9 * Math.max(1, Math.abs(reaction.flux)));
        assert.ok(Array.isArray(reaction.local_parameters));
    }

    // a run that does not update the model leaves the initial state alone
    instance.resetAll();
    const x0 = instance.getValue('X');
    const runWithoutUpdate = () => instance.simulateYaml({ update_model: false, problem: { Duration: 5, StepNumber: 2 } });
    runWithoutUpdate();
    const xEnd = instance.getValue('X');
    assert.notEqual(xEnd, x0);
    assert.equal(instance.getValue('[X]_0'), x0);
    instance.applyInitialState();
    assert.equal(instance.getValue('X'), x0);
    runWithoutUpdate();
    instance.updateInitialState();
    assert.ok(Math.abs(instance.getValue('[X]_0') - xEnd) < 1e-9);
    instance.applyInitialState();
    assert.ok(Math.abs(instance.getValue('X') - xEnd) < 1e-9);
    // reset returns to the new initial state, resetAll to the loaded model
    instance.simulateEx(0, 5, 2);
    instance.reset();
    assert.ok(Math.abs(instance.getValue('X') - xEnd) < 1e-9);
    instance.resetAll();
    assert.equal(instance.getValue('X'), x0);

    instance.destroy();
});

test('errors of a failed 2D run are readable with getMessages', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);

    instance.newModel();
    instance.applyModelChanges({
        compartments: [{ op: 'create', name: 'cell', size: 1 }],
        species: [
            { op: 'create', name: 'X0', compartment: 'cell', initial_concentration: 10, type: 'fixed' },
            { op: 'create', name: 'S1', compartment: 'cell', initial_concentration: 0 },
        ],
        reactions: [
            { op: 'create', name: 'v1', scheme: 'X0 = S1', local_parameters: [{ name: 'k1', value: 1 }, { name: 'k2', value: 0.5 }] },
        ],
    });
    // stochastic simulation needs irreversible reactions
    instance.setMethod(instance.TaskNames.TimeCourse, instance.TC.DIRECT_METHOD);
    assert.deepEqual(instance.simulateEx2D(0, 10, 3), []);
    assert.match(instance.getMessages(), /reversible/);

    instance.destroy();
});

test('preserve decides what a compartment size change keeps', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);
    const data = fs.readFileSync(path.resolve(__dirname, '../example_files/brusselator.cps'), 'utf8');
    const initialX = () => instance.modelInfo.species.find((s) => s.name === 'X').initial_concentration;

    try {
        assert.equal(instance.preserve, 'concentration');
        instance.preserve = 'volume';  // ignored
        assert.equal(instance.preserve, 'concentration');

        assert.equal(instance.loadModel(data).status, 'success');
        const x0 = initialX();
        instance.applyModelChanges({ compartments: [{ name: 'compartment', size: 2 }] });
        assert.equal(initialX(), x0);

        instance.preserve = 'particle_number';
        assert.equal(instance.loadModel(data).status, 'success');
        instance.applyModelChanges({ compartments: [{ name: 'compartment', size: 2 }] });
        assert.ok(Math.abs(initialX() - x0 / 2) < 1e-9);
    } finally {
        instance.preserve = 'concentration';
        instance.destroy();
    }
});

test('loads YeastGlycolysis model', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);
    const data = fs.readFileSync(yeastPath, 'utf8');

    model = instance.loadModel(data);
    assert.ok(model.status != 'error')
    console.log(instance);
    console.log(instance.runTask('Time-Course', true));
    console.log(instance.simulationResults);

    // cleanup
    instance.destroy();
});

test('creates a new empty model', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);
    const data = fs.readFileSync(path.resolve(__dirname, '../example_files/brusselator.cps'), 'utf8');
    const loaded = instance.loadModel(data);
    assert.equal(loaded.status, 'success');
    assert.ok(loaded.species.length > 0);

    const info = instance.newModel();
    assert.equal(info.status, 'success');
    assert.equal(info.species.length, 0);
    assert.equal(info.reactions.length, 0);
    assert.ok(info.model);
    assert.deepEqual(instance.selectionList, ['Time']);

    instance.destroy();
});

test('applies sparse model changes', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);
    const data = fs.readFileSync(path.resolve(__dirname, '../example_files/brusselator.cps'), 'utf8');
    const loaded = instance.loadModel(data);
    assert.equal(loaded.status, 'success');

    const compartment = loaded.compartments[0].name;
    const updated = instance.applyModelChanges({
        species: [{ name: 'X', initial_concentration: 5.0 }],
        model: { name: 'Patched Brusselator' }
    });
    assert.equal(updated.status, 'success');
    assert.equal(updated.model.name, 'Patched Brusselator');
    const x = updated.species.find((s) => s.name === 'X');
    assert.ok(x);
    assert.equal(x.initial_concentration, 5);

    const created = instance.applyModelChanges({
        species: [{ op: 'create', name: 'Z', compartment, initial_concentration: 1 }],
        reactions: [{ op: 'create', name: 'R_XZ', scheme: 'X -> Z', reversible: false }]
    });
    assert.equal(created.status, 'success');
    assert.ok(created.species.some((s) => s.name === 'Z'));
    assert.ok(created.reactions.some((r) => r.name === 'R_XZ'));
    assert.ok(instance.selectionList.includes('Z'));

    const sim = instance.simulateEx(0, 1, 3);
    assert.equal(sim.status, 'success');

    const missing = instance.applyModelChanges({
        species: [{ name: 'does_not_exist', initial_concentration: 1 }]
    });
    assert.equal(missing.status, 'error');

    const renamed = instance.applyModelChanges({
        species: [{ name: 'X', new_name: 'Xrenamed' }]
    });
    assert.equal(renamed.status, 'success');
    assert.ok(renamed.species.some((s) => s.name === 'Xrenamed'));
    assert.ok(!renamed.species.some((s) => s.name === 'X'));
    assert.ok(instance.selectionList.includes('Xrenamed'));
    assert.ok(!instance.selectionList.includes('X'));

    assert.ok(instance.selectionList.includes('Y'));
    const deleted = instance.applyModelChanges({
        species: [{ op: 'delete', name: 'Y' }]
    });
    assert.equal(deleted.status, 'success');
    assert.ok(!deleted.species.some((s) => s.name === 'Y'));
    assert.ok(!instance.selectionList.includes('Y'));
    assert.ok(instance.selectionList.includes('Xrenamed'));

    instance.destroy();
});

test('deletes compartment then creates reaction j0 A -> B', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);
    const data = fs.readFileSync(path.resolve(__dirname, '../example_files/brusselator.cps'), 'utf8');
    const loaded = instance.loadModel(data);
    assert.equal(loaded.status, 'success');

    const compartment = loaded.compartments[0].name;
    const result = instance.applyModelChanges({
        compartments: [{ op: 'delete', name: compartment }],
        reactions: [{ op: 'create', name: 'j0', scheme: 'A -> B' }]
    });
    assert.equal(result.status, 'success');
    assert.ok(result.reactions.some((r) => r.name === 'j0'));
    assert.ok(result.species.some((s) => s.name === 'A'));
    assert.ok(result.species.some((s) => s.name === 'B'));
    assert.ok(result.compartments.length >= 1);
    assert.ok(instance.selectionList.includes('A'));
    assert.ok(instance.selectionList.includes('B'));

    instance.destroy();
});

test('returns a shared simulation matrix without JSON columns', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);
    const data = fs.readFileSync(path.resolve(__dirname, '../example_files/brusselator.cps'), 'utf8');
    const loaded = instance.loadModel(data);
    assert.equal(loaded.status, 'success');

    const full = instance.simulateEx(0, 10, 11, true);
    assert.equal(full.status, 'success');
    assert.ok(Array.isArray(full.columns));

    const matrix = instance.simulationMatrix;
    assert.equal(matrix.rows, full.recorded_steps);
    assert.equal(matrix.cols, full.num_variables);
    assert.ok(matrix.data instanceof Float64Array);
    assert.equal(matrix.data.length, matrix.rows * matrix.cols);

    for (let step = 0; step < matrix.rows; step++) {
        for (let variable = 0; variable < matrix.cols; variable++) {
            assert.equal(matrix.data[step * matrix.cols + variable], full.columns[variable][step]);
        }
    }

    const again = instance.simulationMatrix;
    assert.equal(again.data.buffer, matrix.data.buffer);
    assert.equal(again.data.byteOffset, matrix.data.byteOffset);
    assert.equal(again.data.length, matrix.data.length);

    const first = matrix.data.slice();

    instance.reset();
    const meta = instance.simulateEx(0, 10, 11, false);
    assert.equal(meta.status, 'success');
    assert.ok(Array.isArray(meta.titles));
    assert.equal(meta.columns, undefined);
    assert.equal(meta.recorded_steps, full.recorded_steps);
    assert.equal(meta.num_variables, full.num_variables);

    const fast = instance.simulationMatrix;
    assert.ok(fast.data instanceof Float64Array);
    assert.equal(fast.data.length, first.length);
    for (let i = 0; i < first.length; i++) {
        assert.equal(fast.data[i], first[i]);
    }

    instance.destroy();
});

test('2D simulation results match the nested vector results', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);
    const data = fs.readFileSync(path.resolve(__dirname, '../example_files/brusselator.cps'), 'utf8');
    assert.equal(instance.loadModel(data).status, 'success');

    // the conversion used before: nested WASM vectors, element by element
    const nested = () => instance._vector2dToArray(Module.getSimulationResults2D());
    const check = (result, label) => {
        const expected = nested();
        assert.ok(expected.length > 0, `${label}: has rows`);
        assert.deepEqual(result, expected, label);
    };

    // an unknown name is dropped from the selection, so it adds no column
    for (const selection of [null, ['Time', '[X]', '[Y]'], ['Time', '[X]', 'nonsense', '[Y]']]) {
        const custom = selection !== null;
        if (custom)
            instance.selectionList = selection;
        const kind = custom ? `selection ${selection.join(',')}` : 'default selection';
        if (custom)
            assert.deepEqual(instance.selectionList, ['Time', '[X]', '[Y]'], `${kind}: unknown names dropped`);

        instance.reset();
        const sim = instance.simulate2D();
        check(sim, `simulate2D, ${kind}`);
        if (custom)
            assert.equal(sim[0].length, 3, 'custom selection has 3 columns');

        instance.reset();
        check(instance.simulateEx2D(0, 10, 101), `simulateEx2D, ${kind}`);
        check(instance.simulateYaml2D({ problem: { Duration: 5, StepNumber: 50 } }),
            `simulateYaml2D, ${kind}`);

        // the result is a copy: later runs do not change it
        instance.reset();
        const kept = instance.simulateEx2D(0, 10, 11);
        const copy = kept.map(row => row.slice());
        instance.simulateEx2D(0, 100, 2001);
        assert.deepEqual(kept, copy, `result independent of later runs, ${kind}`);
    }

    instance.destroy();
});

// Recompiling a model with many events (covid.cps has 360)
// leaked ~450 MB per compile in COPASI's CMathContainer::relocate, so the 6th
// model change exhausted the 2 GB heap and crashed.
test('repeated model changes on a model with many events', { skip: largeModelsOnly }, async () => {
    const Module = await getModule();
    const instance = createInstance(Module);
    const data = fs.readFileSync(path.resolve(__dirname, '../example_files/covid.cps'), 'utf8');
    const loaded = instance.loadModel(data);
    assert.equal(loaded.status, 'success');
    const species = loaded.species[loaded.species.length - 1].name;

    for (let i = 0; i < 8; i++) {
        const updated = instance.applyModelChanges({ species: [{ name: species, initial_concentration: 1 + 0.1 * i }] });
        assert.equal(updated.status, 'success', `model change ${i + 1}`);
    }
    instance.resetAll();
    const result = instance.simulateEx(0, 10, 11);
    assert.equal(result.status, 'success');

    instance.destroy();
});

// Repeated loads, simulations and value changes must neither
// fail nor grow the heap. The small models run everywhere (CI included); the
// large ones only with COPASIJS_TEST_LARGE_MODELS=1. covid leaked ~450 MB per
// recompile before the COPASI relocate fix, far above the limit below.
const REPEAT_ROUNDS = 4;
const RSS_GROWTH_LIMIT_MB = 300;
for (const [file, large] of [
    ['brusselator.cps', false],
    ['MAPK-HF96-layout.cps', false],
    ['NF-kappaB.cps', true],
    ['covid.cps', true],
]) {
    test(`repeated operations on ${file}`, { skip: large && largeModelsOnly }, async () => {
        const Module = await getModule();
        const instance = createInstance(Module);
        const data = fs.readFileSync(path.resolve(__dirname, '../example_files', file), 'utf8');
        let baseline = 0;

        for (let round = 0; round < REPEAT_ROUNDS; round++) {
            const at = `${file} round ${round + 1}`;
            const info = instance.loadModel(data);
            assert.equal(info.status, 'success', `${at}: loadModel`);
            const species = info.species[info.species.length - 1].name;
            const numSpecies = info.species.length;

            const sim = instance.simulateEx(0, 100, 1001);
            assert.equal(sim.status, 'success', `${at}: simulateEx`);
            assert.equal(sim.columns.length, sim.titles.length, `${at}: simulateEx columns`);

            const sim2d = instance.simulateEx2D(0, 100, 1001);
            assert.ok(sim2d.length > 0 && sim2d[0].length > 0, `${at}: simulateEx2D`);

            const meta = instance.simulateEx(0, 100, 1001, false);
            assert.equal(meta.status, 'success', `${at}: simulateEx without data`);
            const matrix = instance.simulationMatrix;
            assert.equal(matrix.data.length, matrix.rows * matrix.cols, `${at}: simulationMatrix`);

            for (let i = 0; i < 50; i++) {
                assert.equal(instance.floatingSpeciesConcentrations.length > 0, true);
                instance.reactionRates;
            }

            for (let i = 0; i < 50; i++) {
                instance.setValue(species, 1 + i / 50);
            }

            const selection = instance.selectionList;
            instance.selectionList = selection;
            assert.deepEqual(instance.selectionList, selection, `${at}: selectionList round trip`);

            for (let i = 0; i < 2; i++) {
                const changed = instance.applyModelChanges({ species: [{ name: species, initial_concentration: 1 + i }] });
                assert.equal(changed.status, 'success', `${at}: applyModelChanges ${i + 1}`);
                assert.equal(changed.species.length, numSpecies, `${at}: applyModelChanges keeps species`);
            }

            instance.resetAll();
            instance.reset();
            let t = 0;
            for (let i = 0; i < 20; i++) {
                t = instance.oneStep(t, 0.1);
                assert.ok(Number.isFinite(t), `${at}: oneStep ${i + 1}`);
                instance.selectedValues;
            }

            if (round === 0) {
                // covid's steady state takes too long for a test
                if (file !== 'covid.cps') {
                    instance.steadyState();
                    instance.computeMca();
                }
                baseline = process.memoryUsage().rss;
            }
        }

        const growth = (process.memoryUsage().rss - baseline) / 1048576;
        assert.ok(growth < RSS_GROWTH_LIMIT_MB,
            `${file}: RSS grew ${growth.toFixed(0)} MB after the first round (limit ${RSS_GROWTH_LIMIT_MB} MB)`);

        instance.destroy();
    });
}

// oneStep and simulateEx follow the agreed simulation API. A run continues from the current state, labelled with
// the requested start time; it never resets and never integrates up to the start.
test('oneStep and simulateEx follow the agreed simulation API time semantics', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);
    const data = fs.readFileSync(path.resolve(__dirname, '../example_files/brusselator.cps'), 'utf8');
    assert.equal(instance.loadModel(data).status, 'success');

    // reference: one run from the initial state, dt = 0.001
    instance.reset();
    const ref = instance.simulateEx2D(0, 10, 10001);
    const stateAt = (t) => ref[Math.round(t * 1000)].slice(1);
    const state = () => instance.selectedValues.slice(1);
    const close = (actual, expected, what) => {
        for (let i = 0; i < expected.length; i++) {
            const tol = 1e-5 * Math.max(1, Math.abs(expected[i]));
            assert.ok(Math.abs(actual[i] - expected[i]) <= tol,
                `${what}: [${actual}] differs from [${expected}]`);
        }
    };
    const stepTo = (end) => { instance.reset(); let t = 0; while (t < end - 1e-9) t = instance.oneStep(t, 0.1); };
    const ends = (rows) => [rows[0].slice(1), rows[rows.length - 1].slice(1)];

    // stepping from 0 follows the reference
    instance.reset();
    let t = 0;
    for (let i = 1; i <= 20; i++) {
        t = instance.oneStep(t, 0.1);
        assert.ok(Math.abs(instance.selectedValues[0] - t) < 1e-9, `model time after step ${i}`);
        close(state(), stateAt(t), `step ${i}`);
    }

    // a later start time labels the current state
    instance.reset();
    assert.ok(Math.abs(instance.oneStep(1.0, 0.1) - 1.1) < 1e-12);
    close(state(), stateAt(0.1), 'oneStep(1.0, 0.1) after reset');

    // an earlier start time continues without reset
    stepTo(2.0);
    assert.ok(Math.abs(instance.oneStep(0, 0.1) - 0.1) < 1e-12);
    close(state(), stateAt(2.1), 'oneStep(0, 0.1) at t = 2');

    // repeated simulateEx continues from the end state
    instance.reset();
    instance.simulateEx2D(0, 1, 11);
    let [first, last] = ends(instance.simulateEx2D(0, 1, 11));
    close(first, stateAt(1), 'second simulateEx(0, 1) start');
    close(last, stateAt(2), 'second simulateEx(0, 1) end');

    // simulateEx with a later start labels the current state
    instance.reset();
    const later = instance.simulateEx2D(2, 3, 11);
    assert.ok(Math.abs(later[0][0] - 2) < 1e-12 && Math.abs(later[10][0] - 3) < 1e-12, 'labels 2..3');
    [first, last] = ends(later);
    close(first, stateAt(0), 'simulateEx(2, 3) start');
    close(last, stateAt(1), 'simulateEx(2, 3) end');

    // simulateEx after stepping continues from the stepped state
    stepTo(2.0);
    [first, last] = ends(instance.simulateEx2D(0, 1, 11));
    close(first, stateAt(2), 'simulateEx(0, 1) after stepping, start');
    close(last, stateAt(3), 'simulateEx(0, 1) after stepping, end');

    // reset returns to the initial time and state
    instance.oneStep(5.0, 0.1);
    instance.reset();
    close(instance.selectedValues, [0, 3, 3], 'reset');

    // the cost of a step does not depend on the start time (was ~150x at 1000)
    const cost = (t0) => {
        instance.reset();
        const start = process.hrtime.bigint();
        for (let i = 0; i < 50; i++) instance.oneStep(t0, 0.1);
        return Number(process.hrtime.bigint() - start);
    };
    cost(0); // warm up
    const ratio = cost(1000) / cost(0);
    assert.ok(ratio < 3, `oneStep at t0 = 1000 costs ${ratio.toFixed(1)}x as much as at t0 = 0`);

    instance.destroy();
});

// setValue reuses the update sequence of a value until the model is
// recompiled. A structural change must be picked up: here a parameter starts
// to drive (and later stops driving) a species' initial concentration.
test('setValue follows structural model changes', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);
    const data = fs.readFileSync(path.resolve(__dirname, '../example_files/brusselator.cps'), 'utf8');
    assert.equal(instance.loadModel(data).status, 'success');

    const initial = (name) => instance.modelInfo.species.find((s) => s.name === name).initial_concentration;
    const apply = (patch) => {
        const result = instance.applyModelChanges(patch);
        assert.equal(result.status, 'success', JSON.stringify(result));
    };
    const near = (actual, expected, what) => assert.ok(Math.abs(actual - expected) < 1e-9, `${what}: ${actual} != ${expected}`);

    apply({ global_parameters: [{ op: 'create', name: 'kc', initial_value: 2 }] });
    instance.setValue('kc', 3);
    instance.setValue('Y', 1.5);
    near(initial('Y'), 1.5, 'Y before the assignment');

    apply({ species: [{ name: 'Y', initial_expression: '{Values[kc]} * 2' }] });
    for (const kc of [5, 7, 5]) {
        instance.setValue('kc', kc);
        near(initial('Y'), 2 * kc, `Y with kc = ${kc}`);
    }

    apply({ species: [{ name: 'Y', initial_expression: '' }] });
    instance.setValue('kc', 11);
    instance.setValue('Y', 4);
    instance.setValue('kc', 13);
    near(initial('Y'), 4, 'Y after removing the assignment');

    apply({ species: [{ op: 'delete', name: 'Y' }] });
    instance.setValue('X', 2.5);
    near(initial('X'), 2.5, 'X after deleting Y');

    assert.equal(instance.loadModel(data).status, 'success');
    instance.setValue('Y', 0.75);
    near(initial('Y'), 0.75, 'Y after reloading');

    instance.destroy();
});

test('Lyapunov exponents: settings, run and results', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);
    const data = fs.readFileSync(path.resolve(__dirname, '../example_files/brusselator.cps'), 'utf8');
    assert.equal(instance.loadModel(data).status, 'success');

    const task = instance.TaskNames.LyapunovExponents;
    assert.deepEqual(instance.getLyapunovResults(), { status: 'error', messages: 'no results' });

    const settings = instance.getTaskSettings(task);
    assert.equal(settings.method.name, 'Wolf Method');
    assert.ok('TransientTime' in settings.problem);

    // 3 exponents for 2 independent variables fail
    settings.problem.ExponentNumber = 3;
    settings.method['Overall time'] = 100;
    assert.ok(instance.setTaskSettings(task, settings));
    assert.equal(instance.runLyapunov(), false);
    let results = instance.getLyapunovResults();
    assert.equal(results.status, 'error');
    assert.ok(results.messages.length > 0 && results.messages !== 'no results');

    settings.problem.ExponentNumber = 2;
    settings.problem.DivergenceRequested = true;
    assert.ok(instance.setTaskSettings(task, settings));
    assert.equal(instance.getTaskSettings(task).problem.ExponentNumber, 2);
    assert.ok(instance.runLyapunov(true));
    results = instance.getLyapunovResults();
    assert.equal(results.status, 'success', JSON.stringify(results));
    assert.equal(results.exponents.length, 2);
    const [l1, l2] = results.exponents;
    assert.ok(Math.abs(l1) < 0.05, `largest exponent ${l1}`);
    assert.ok(l2 < 0, `second exponent ${l2}`);
    assert.ok(Math.abs(results.sum - (l1 + l2)) < 1e-9);
    assert.ok(Number.isFinite(results.divergence));

    settings.problem.DivergenceRequested = false;
    assert.ok(instance.setTaskSettings(task, settings));
    assert.ok(instance.runLyapunov(true));
    results = instance.getLyapunovResults();
    assert.equal(results.status, 'success');
    assert.ok(!('divergence' in results));

    instance.destroy();
});

test('sensitivities', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);
    const data = fs.readFileSync(path.resolve(__dirname, '../example_files/brusselator.cps'), 'utf8');
    assert.equal(instance.loadModel(data).status, 'success');

    const task = instance.TaskNames.Sensitivities;
    assert.deepEqual(instance.getSensitivityResults(), { status: 'error', messages: 'no results' });
    assert.equal(instance.getScaledSensitivities(), null);

    const settings = instance.getTaskSettings(task);
    assert.deepEqual(settings, instance.getSensitivitySettings());
    assert.equal(settings.sub_task, 'Steady State');
    assert.equal(settings.effect, 'Non-Constant Concentrations of Species');
    assert.ok(instance.setTaskSettings(task, settings));

    // the options list the names the settings accept
    const options = instance.getSensitivityOptions();
    assert.equal(options.sub_task, 'Steady State');
    assert.equal(options.sub_tasks.length, 6);
    assert.ok(options.effects.includes('Single Object'));
    assert.ok(options.effects.includes(settings.effect));
    assert.ok(!options.effects.includes('Not Set'));
    assert.ok(options.causes.includes('Not Set'));
    assert.deepEqual(instance.getSensitivityOptions('Optimization').effects, ['Single Object']);
    assert.deepEqual(instance.getSensitivityOptions('Sometimes'), {});
    assert.ok(instance.getMessages().includes('not a valid sub_task'));
    assert.ok(!instance.setSensitivitySettings({ effect: 'Not Set' }));
    instance.getMessages();

    // steady state X = A k1(R1)/k1(R4), Y = k1(R3) B / (k1(R2) X)
    assert.ok(instance.setSensitivitySettings({ cause: 'Local Parameter Values', secondary_cause: 'Not Set' }));
    assert.ok(instance.runSensitivities());
    const results = instance.getSensitivityResults();
    assert.equal(results.status, 'success', JSON.stringify(results));
    const scaled = results.scaled;
    assert.equal(scaled.dimensions.length, 2);
    const [species, parameters] = scaled.dimensions.map(d => d.names);
    const value = (s, p) => scaled.values[species.indexOf(s)][parameters.indexOf(p)];
    assert.ok(Math.abs(value('[X]', '(R1).k1') - 1) < 1e-3);
    assert.ok(Math.abs(value('[X]', '(R4).k1') + 1) < 1e-3);
    assert.ok(Math.abs(value('[Y]', '(R2).k1') + 1) < 1e-3);
    assert.ok(Math.abs(value('[Y]', '(R3).k1') - 1) < 1e-3);
    assert.deepEqual(instance.getScaledSensitivities(), scaled);
    assert.deepEqual(instance.getUnscaledSensitivities(), results.unscaled);
    assert.equal(instance.getSummarizedSensitivities().dimensions.length, 1);

    // a single effect and cause: a number, no summarized result
    assert.ok(instance.setSensitivitySettings({ effect: '[X]', cause: '[A]_0' }));
    const single = instance.getScaledSensitivities(true);
    assert.equal(single.dimensions.length, 0);
    assert.ok(Math.abs(single.values - 1) < 1e-3);
    assert.equal(instance.getSummarizedSensitivities(), null);

    // invalid settings change nothing
    const before = instance.getSensitivitySettings();
    assert.equal(instance.setSensitivitySettings({ effect: 'Initial Concentrations' }), false);
    assert.ok(instance.getMessages().includes('not available as effect'));
    assert.equal(instance.setSensitivitySettings({ sub_task: 'Sometimes' }), false);
    assert.deepEqual(instance.getSensitivitySettings(), before);

    instance.destroy();
});

test('elementary flux modes', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);
    const data = fs.readFileSync(path.resolve(__dirname, '../example_files/brusselator.cps'), 'utf8');
    assert.equal(instance.loadModel(data).status, 'success');

    // R1: A -> X, R2: 2X + Y -> 3X, R3: B + X -> Y + D, R4: X -> E
    const modes = instance.getElementaryFluxModes();
    assert.equal(modes.length, 2, JSON.stringify(modes));
    const byReactions = (names) => modes.find(m => m.reactions.map(r => r.name).sort().join() === names.join());
    const ae = byReactions(['R1', 'R4']);
    const bd = byReactions(['R2', 'R3']);
    assert.ok(ae && bd, JSON.stringify(modes));
    assert.equal(ae.net_reaction, 'A -> E');
    assert.equal(ae.internal_species, 'X');
    assert.equal(bd.net_reaction, 'B -> D');
    assert.deepEqual(bd.internal_species.split(', ').sort(), ['X', 'Y']);
    assert.deepEqual([...bd.reaction_name].sort(), ['1 * R2', '1 * R3']);
    for (const mode of modes) {
        assert.equal(mode.reversible, false);
        mode.reactions.forEach(r => assert.equal(r.coefficient, 1));
    }
    assert.deepEqual(modes.map(m => m.index), [0, 1]);
    assert.deepEqual(instance.getElementaryFluxModes(), modes);

    instance.newModel();
    assert.deepEqual(instance.getElementaryFluxModes(), []);

    instance.destroy();
});

test('parameter scan: settings, run and results', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);
    const data = fs.readFileSync(path.resolve(__dirname, '../example_files/brusselator.cps'), 'utf8');
    assert.equal(instance.loadModel(data).status, 'success');

    // the steady state of the brusselator is X = A (all rate constants are 1)
    const assertXEqualsA = (result) => {
        const [a, x] = result.columns;
        a.forEach((value, i) => assert.ok(Math.abs(x[i] - value) < 1e-6 * value, `row ${i}: ${x[i]} vs ${value}`));
    };

    const task = instance.TaskNames.Scan;
    // a new subtask gets COPASI's default output: during for a time course only
    assert.ok(instance.setScanSettings({ subtask: instance.TaskNames.TimeCourse }));
    assert.deepEqual(instance.getScanSettings().output_specification, ['During']);
    assert.ok(instance.setScanSettings({
        subtask: instance.TaskNames.SteadyState,
        scan_items: [{ item: '[A]_0', values: [0.5, 1, 2] }],
    }));
    const settings = instance.getTaskSettings(task);
    assert.deepEqual(settings, instance.getScanSettings());
    assert.equal(settings.subtask, 'Steady-State');
    assert.deepEqual(settings.output_specification, []);
    assert.equal(settings.scan_items[0].item, '[A]_0');
    assert.deepEqual(settings.scan_items[0].values, [0.5, 1, 2]);
    assert.equal(settings.scan_items[0].use_values, true);
    assert.ok(instance.setTaskSettings(task, settings));
    assert.deepEqual(instance.getScanSettings(), settings);

    let result = instance.runScan(['[A]_0', '[X]']);
    assert.equal(result.status, 'success', JSON.stringify(result));
    assert.deepEqual(result.titles, ['[A]_0', '[X]']);
    assert.equal(result.recorded_steps, 3);
    assert.deepEqual(result.run_starts, [0]);
    assert.deepEqual(result.columns[0], [0.5, 1, 2]);
    assertXEqualsA(result);

    // output given as CNs
    const aCN = settings.scan_items[0].cn;
    result = instance.runScan([aCN, '[X]']);
    assert.equal(result.status, 'success', JSON.stringify(result));
    assert.deepEqual(result.titles, [aCN, '[X]']);
    assert.deepEqual(result.columns[0], [0.5, 1, 2]);
    assertXEqualsA(result);

    // nested items, random sampling, settings passed to runScan
    assert.ok(instance.setScanItems([{ type: 'repeat', num_steps: 10 }]));
    assert.ok(instance.addScanItem({ type: 'random', item: '[A]_0', min: 1, max: 2, distribution: 'uniform' }));
    assert.equal(instance.getScanItems().length, 2);
    result = instance.runScan(['[A]_0', '[X]']);
    assert.equal(result.recorded_steps, 10);
    result.columns[0].forEach(a => assert.ok(a >= 1 && a <= 2, `${a}`));
    assertXEqualsA(result);

    // time course rows during each run, in blocks
    assert.ok(instance.setTaskSettings('Time-Course', { problem: { StepNumber: 10, Duration: 1, OutputStartTime: 0 } }));
    result = instance.runScan(['Time', '[X]'], {
        subtask: instance.TaskNames.TimeCourse,
        scan_items: [{ item: '[A]_0', values: [1, 2] }],
    });
    assert.equal(result.status, 'success', JSON.stringify(result));
    assert.equal(result.run_starts.length, 2);
    assert.equal(result.recorded_steps, 2 * result.run_starts[1]);
    assert.equal(result.columns[0][result.run_starts[1]], 0);

    // default output: the selection list
    result = instance.runScan();
    assert.deepEqual(result.titles, instance.selectionList);

    // invalid settings change nothing and return an error from runScan
    const before = instance.getScanSettings();
    assert.equal(instance.setScanSettings({ subtask: 'No Such Task' }), false);
    assert.ok(instance.getMessages().includes('not a valid subtask'));
    assert.equal(instance.setScanItems([{ item: '[NoSuchSpecies]_0' }]), false);
    assert.deepEqual(instance.getScanSettings(), before);
    result = instance.runScan(null, { scan_items: [{ type: 'bogus' }] });
    assert.equal(result.status, 'error');
    assert.ok(result.messages.includes('bogus'));
    result = instance.runScan(['nothing']);
    assert.equal(result.status, 'error');

    instance.destroy();
});

test('conserved moieties', async () => {
    const Module = await getModule();
    const instance = createInstance(Module);
    const data = fs.readFileSync(path.resolve(__dirname, '../example_files/MAPK-HF96-layout.cps'), 'utf8');
    assert.equal(instance.loadModel(data).status, 'success');

    let moieties = instance.getMoieties();
    assert.ok(Array.isArray(moieties) && moieties.length > 0);
    for (const m of moieties) {
        assert.equal(m.unit, 'µmol');
        assert.ok(m.expression.startsWith(m.dependent_species), m.expression);
        assert.ok(Number.isFinite(m.total_amount) && Number.isFinite(m.total_number));
    }

    // the totals follow the initial values
    const dependent = moieties[0].dependent_species;
    const before = moieties[0].total_amount;
    const species = instance.modelInfo.species.find((s) => s.name === dependent);
    const volume = instance.modelInfo.compartments.find((c) => c.name === species.compartment).initial_size;
    instance.setValue(dependent, species.initial_concentration + 1);
    moieties = instance.getMoieties();
    assert.ok(Math.abs(moieties[0].total_amount - (before + volume)) < 1e-9 * Math.abs(before + volume));

    instance.newModel();
    assert.deepEqual(instance.getMoieties(), []);
    instance.destroy();
});

test('conserved moieties of NF-kappaB.cps', { skip: largeModelsOnly }, async () => {
    const Module = await getModule();
    const instance = createInstance(Module);
    const data = fs.readFileSync(path.resolve(__dirname, '../example_files/NF-kappaB.cps'), 'utf8');
    assert.equal(instance.loadModel(data).status, 'success');

    const moieties = instance.getMoieties();
    assert.equal(moieties.length, 1);
    // total NF-kB; which member COPASI makes dependent depends on its
    // reduction of the stoichiometry, so compare the members
    const members = moieties[0].expression.split(' + ').sort();
    assert.deepEqual(members, ['IKKIkBa-NF-kB', 'IKKIkBb-NF-kB', 'IKKIkBe-NF-kB', 'IkBa-NF-kB', 'IkBan-NF-kBn',
        'IkBb-NF-kB', 'IkBbn-NF-kBn', 'IkBe-NF-kB', 'IkBen-NF-kBn', 'NF-kB', 'NF-kBn'].sort());
    assert.ok(members.includes(moieties[0].dependent_species));
    assert.ok(Math.abs(moieties[0].total_amount - 0.1) < 1e-6, String(moieties[0].total_amount));
    instance.destroy();
});
