//#include <catch2/catch_test_macros.hpp>
//#include <catch2/catch_approx.hpp>
//#include <catch2/matchers/catch_matchers_vector.hpp>
#define CATCH_CONFIG_RUNNER
#include <catch.hpp>
#define COPASI_MAIN
#include "copasijs.h"

#include <cstdlib>
#include <algorithm>
#include <cmath>
#include <functional>
#include <filesystem>
#include <regex>


class Instance {
public:
    Instance() {
        
    }

    ~Instance() {
        destroyAPI();
    }
};

/**
 * Tries to find the test file in the srcdir environment variable.
 *
 * @param fileName the filename relative to this tests srcdir
 *        environment variable.
 *
 * If the filename cannot be found, the test from which this function
 * is called will fail.
 *
 * @return the full path to the test file
 */
std::string getTestFile(const std::string& fileName)
{
  std::stringstream str;
  char* srcDir = getenv("srcdir");

  if (srcDir != NULL) str << srcDir;
  else str << ".";

  str << "/" << fileName;
  std::string fullName = str.str();

  return fullName;
}

TEST_CASE("Test version", "[copasijs]") {
    std::string version = getVersion();
    CAPTURE(version);
    REQUIRE(!version.empty());
}

TEST_CASE("New Model", "[copasijs][newmodel]")
{
    using nlohmann::ordered_json;

    Instance instance;
    std::string loaded = loadFromFile(getTestFile("../example_files/brusselator.cps"));
    REQUIRE(!loaded.empty());
    auto loadedInfo = ordered_json::parse(loaded);
    REQUIRE(loadedInfo["status"] == "success");
    REQUIRE(!loadedInfo["species"].empty());

    auto info = ordered_json::parse(newModel());
    CAPTURE(info.dump());
    REQUIRE(info["status"] == "success");
    REQUIRE(info["species"].empty());
    REQUIRE(info["reactions"].empty());
    REQUIRE(info.contains("model"));

    auto selectionList = getSelectionList();
    REQUIRE_THAT(selectionList, Catch::Matchers::Equals(std::vector<std::string>{"Time"}));
}

TEST_CASE("Load Model", "[copasijs][brusselator]") 
{
    Instance instance;
    std::string model = loadFromFile(getTestFile("../example_files/brusselator.cps"));
    REQUIRE(!model.empty());
    REQUIRE(model != "Error loading model");

    auto selectionList = getSelectionList();
    REQUIRE_THAT(selectionList, Catch::Matchers::Equals(std::vector<std::string>{"Time", "X", "Y"}));
    auto selectionValues = getSelectionValues();
    REQUIRE(selectionValues.size() == 3);
    REQUIRE_THAT(selectionValues, Catch::Matchers::Approx(std::vector<double>{0, 3, 3}));

    // lets have a look at the time course settings
    auto timeCourseSettings = getTimeCourseSettings();
    CAPTURE(timeCourseSettings);

    // now simulate using onestep
    double time = 0;
    double stepSize = 1;
    double numSteps = 11;
    std::vector<double> timePoints;
    std::vector<double> xPoints;
    std::vector<double> yPoints;
    while (time < numSteps) {
        oneStep(time, stepSize);
        timePoints.push_back(time);
        auto values = getSelectionValues();
        xPoints.push_back(values[1]);
        yPoints.push_back(values[2]);
        time += stepSize;
    }
    REQUIRE(timePoints.size() == 11);
    REQUIRE_THAT(timePoints, Catch::Matchers::Approx(std::vector<double>{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10}));

    reset();

    // ensure that time is again 0
    selectionValues = getSelectionValues();
    REQUIRE(selectionValues.size() == 3);
    REQUIRE_THAT(selectionValues, Catch::Matchers::Approx(std::vector<double>{0, 3, 3}));

    // now run a simulation to look that the json format is in the expected format
    auto data = simulateEx(0, 10, 11);
    CAPTURE(data);
    auto json = nlohmann::json::parse(data);
    REQUIRE(json["titles"][0] == "Time");
    REQUIRE(json["columns"][0].size() == json["recorded_steps"].get<int>());
}

// oneStep and simulateEx follow the agreed simulation API. A run continues
// from the current state, labelled with the requested start time; it never
// resets and never integrates up to the start.
namespace
{
struct Reference
{
  std::vector<double> data; // rows of Time, X, Y; dt = 0.001
  size_t cols = 0;

  // X and Y of the reference at time t
  std::vector<double> stateAt(double t) const
  {
    size_t row = static_cast<size_t>(t * 1000.0 + 0.5);
    return {data[row * cols + 1], data[row * cols + 2]};
  }
};

Reference brusselatorReference()
{
  reset();
  simulateEx(0, 10, 10001, false);
  Reference ref;
  ref.data = getSimulationMatrixData();
  ref.cols = getSimulationMatrixCols();
  REQUIRE(ref.cols == 3);
  REQUIRE(getSimulationMatrixRows() == 10001);
  reset();
  return ref;
}

std::vector<double> currentState()
{
  auto values = getSelectionValues();
  return {values[1], values[2]};
}

std::vector<std::vector<double>> matrixRows()
{
  const auto& data = getSimulationMatrixData();
  size_t cols = getSimulationMatrixCols();
  std::vector<std::vector<double>> rows;
  for (size_t r = 0; r < getSimulationMatrixRows(); ++r)
    rows.emplace_back(data.begin() + r * cols, data.begin() + (r + 1) * cols);
  return rows;
}

void stepTo(double end, double h)
{
  reset();
  double t = 0;
  while (t < end - 1e-9)
    t = oneStep(t, h);
}

const auto approxState = [](const std::vector<double>& expected)
{
  return Catch::Matchers::Approx(expected).epsilon(1e-5);
};
}

TEST_CASE("oneStep and simulateEx follow the agreed simulation API time semantics", "[copasijs][timesemantics]")
{
  Instance instance;
  std::string model = loadFromFile(getTestFile("../example_files/brusselator.cps"));
  REQUIRE(!model.empty());
  const auto ref = brusselatorReference();

  SECTION("stepping from 0 follows the reference")
  {
    double t = 0;
    for (int i = 1; i <= 20; ++i)
    {
      double next = oneStep(t, 0.1);
      CAPTURE(i, t, next);
      REQUIRE(next == Approx(t + 0.1));
      t = next;
      REQUIRE(getSelectionValues()[0] == Approx(t));
      REQUIRE_THAT(currentState(), approxState(ref.stateAt(t)));
    }
  }

  SECTION("oneStep with a later start time labels the current state")
  {
    REQUIRE(oneStep(1.0, 0.1) == Approx(1.1));
    REQUIRE(getSelectionValues()[0] == Approx(1.1));
    REQUIRE_THAT(currentState(), approxState(ref.stateAt(0.1)));
  }

  SECTION("oneStep with an earlier start time continues without reset")
  {
    stepTo(2.0, 0.1);
    REQUIRE_THAT(currentState(), approxState(ref.stateAt(2.0)));
    REQUIRE(oneStep(0, 0.1) == Approx(0.1));
    REQUIRE(getSelectionValues()[0] == Approx(0.1));
    REQUIRE_THAT(currentState(), approxState(ref.stateAt(2.1)));
  }

  SECTION("repeated simulateEx continues from the end state")
  {
    simulateEx(0, 1, 11, false);
    simulateEx(0, 1, 11, false);
    auto rows = matrixRows();
    REQUIRE(rows.size() == 11);
    REQUIRE(rows.front()[0] == Approx(0));
    REQUIRE(rows.back()[0] == Approx(1));
    REQUIRE_THAT((std::vector<double>{rows.front()[1], rows.front()[2]}), approxState(ref.stateAt(1)));
    REQUIRE_THAT((std::vector<double>{rows.back()[1], rows.back()[2]}), approxState(ref.stateAt(2)));
  }

  SECTION("simulateEx with a later start time labels the current state")
  {
    simulateEx(2, 3, 11, false);
    auto rows = matrixRows();
    REQUIRE(rows.size() == 11);
    REQUIRE(rows.front()[0] == Approx(2));
    REQUIRE(rows.back()[0] == Approx(3));
    REQUIRE_THAT((std::vector<double>{rows.front()[1], rows.front()[2]}), approxState(ref.stateAt(0)));
    REQUIRE_THAT((std::vector<double>{rows.back()[1], rows.back()[2]}), approxState(ref.stateAt(1)));
    REQUIRE(getSelectionValues()[0] == Approx(3));
  }

  SECTION("simulateEx after stepping continues from the stepped state")
  {
    stepTo(2.0, 0.1);
    simulateEx(0, 1, 11, false);
    auto rows = matrixRows();
    REQUIRE(rows.front()[0] == Approx(0));
    REQUIRE_THAT((std::vector<double>{rows.front()[1], rows.front()[2]}), approxState(ref.stateAt(2)));
    REQUIRE_THAT((std::vector<double>{rows.back()[1], rows.back()[2]}), approxState(ref.stateAt(3)));
  }

  SECTION("simulate with the settings continues and starts at the initial time")
  {
    simulateEx(0, 1, 11, false); // settles the settings to 0..1, 10 steps
    reset();
    simulate(false);
    auto first = matrixRows();
    simulate(false);
    auto second = matrixRows();
    REQUIRE(second.front()[0] == Approx(first.front()[0]));
    REQUIRE_THAT((std::vector<double>{second.front()[1], second.front()[2]}),
                 approxState(std::vector<double>{first.back()[1], first.back()[2]}));
  }

  SECTION("reset returns to the initial time and state after labelled runs")
  {
    oneStep(5.0, 0.1);
    simulateEx(7, 8, 11, false);
    reset();
    REQUIRE_THAT(getSelectionValues(), Catch::Matchers::Approx(std::vector<double>{0, 3, 3}));
    // a later simulateEx from 0 is the reference again
    simulateEx(0, 1, 11, false);
    auto rows = matrixRows();
    REQUIRE_THAT((std::vector<double>{rows.back()[1], rows.back()[2]}), approxState(ref.stateAt(1)));
  }
}

// setValue reuses the update sequence of a value until the model is
// recompiled. A structural change must be picked up: here a parameter starts
// to drive (and later stops driving) a species' initial concentration.
TEST_CASE("setValue follows structural model changes", "[copasijs][setValue][structure]")
{
  using nlohmann::ordered_json;
  Instance instance;
  REQUIRE(!loadFromFile(getTestFile("../example_files/brusselator.cps")).empty());

  auto initialConcentration = [](const std::string& species)
  {
    auto info = buildModelInfo();
    for (auto& s : info["species"])
      if (s["name"] == species)
        return s["initial_concentration"].get<double>();
    return std::numeric_limits<double>::quiet_NaN();
  };
  auto apply = [](const ordered_json& patch)
  {
    auto result = ordered_json::parse(applyModelChanges(patch.dump()));
    CAPTURE(patch.dump(), result.dump());
    REQUIRE(result["status"] == "success");
  };

  apply({{"global_parameters", {{{"op", "create"}, {"name", "kc"}, {"initial_value", 2}}}}});
  setValue("kc", 3); // the sequence of kc has no dependents yet
  REQUIRE(getValue("kc") == Approx(3));
  setValue("Y", 1.5);
  REQUIRE(initialConcentration("Y") == Approx(1.5));

  // Y's initial concentration now depends on kc
  apply({{"species", {{{"name", "Y"}, {"initial_expression", "{Values[kc]} * 2"}}}}});
  for (double kc : {5.0, 7.0, 5.0})
  {
    setValue("kc", kc);
    CAPTURE(kc);
    REQUIRE(initialConcentration("Y") == Approx(2 * kc));
  }

  // and no longer
  apply({{"species", {{{"name", "Y"}, {"initial_expression", ""}}}}});
  setValue("kc", 11);
  setValue("Y", 4);
  REQUIRE(initialConcentration("Y") == Approx(4));
  setValue("kc", 13);
  REQUIRE(initialConcentration("Y") == Approx(4));

  // removing a species and setting the others
  apply({{"species", {{{"op", "delete"}, {"name", "Y"}}}}});
  setValue("X", 2.5);
  REQUIRE(initialConcentration("X") == Approx(2.5));

  // another model, then the first one again
  REQUIRE(!loadFromFile(getTestFile("../example_files/MAPK-HF96-layout.cps")).empty());
  auto mapkInfo = buildModelInfo();
  auto mapkSpecies = mapkInfo["species"].back()["name"].get<std::string>();
  setValue(mapkSpecies, 0.25);
  REQUIRE(initialConcentration(mapkSpecies) == Approx(0.25));

  REQUIRE(!loadFromFile(getTestFile("../example_files/brusselator.cps")).empty());
  setValue("X", 1.25);
  REQUIRE(initialConcentration("X") == Approx(1.25));
  setValue("Y", 0.75);
  REQUIRE(initialConcentration("Y") == Approx(0.75));
}

TEST_CASE("Simulation matrix skips JSON columns", "[copasijs][matrix]")
{
    Instance instance;
    std::string model = loadFromFile(getTestFile("../example_files/brusselator.cps"));
    REQUIRE(!model.empty());

    auto full = nlohmann::json::parse(simulateEx(0, 10, 11, true));
    REQUIRE(full["status"] == "success");
    REQUIRE(full["titles"][0] == "Time");
    REQUIRE(full.contains("columns"));

    const int steps = full["recorded_steps"].get<int>();
    const int vars = full["num_variables"].get<int>();
    REQUIRE(steps == 11);
    REQUIRE(vars == 3);
    REQUIRE(getSimulationMatrixRows() == static_cast<size_t>(steps));
    REQUIRE(getSimulationMatrixCols() == static_cast<size_t>(vars));

    const auto& matrix = getSimulationMatrixData();
    REQUIRE(matrix.size() == static_cast<size_t>(steps * vars));
    const double* ptr = matrix.data();
    REQUIRE(getSimulationMatrixData().data() == ptr);

    std::vector<double> expected;
    expected.reserve(matrix.size());
    for (int step = 0; step < steps; ++step)
    {
        for (int var = 0; var < vars; ++var)
            expected.push_back(full["columns"][var][step].get<double>());
    }
    REQUIRE_THAT(matrix, Catch::Matchers::Approx(expected));

    std::vector<double> first(matrix.begin(), matrix.end());

    reset();
    auto meta = nlohmann::json::parse(simulateEx(0, 10, 11, false));
    REQUIRE(meta["status"] == "success");
    REQUIRE(meta["titles"][0] == "Time");
    REQUIRE_FALSE(meta.contains("columns"));
    REQUIRE(meta["recorded_steps"].get<int>() == steps);
    REQUIRE(meta["num_variables"].get<int>() == vars);

    const auto& fast = getSimulationMatrixData();
    REQUIRE(fast.size() == first.size());
    REQUIRE_THAT(fast, Catch::Matchers::Approx(first));
}

TEST_CASE("Simulate SBML multiple times", "[copasijs][multiple]")
{
    Instance instance;
    std::string model = loadFromFile(getTestFile("../example_files/oscli.xml"));

    auto data = simulateEx(0, 10, 11);
    CAPTURE(data);
    auto json = nlohmann::json::parse(data);
    REQUIRE(json["recorded_steps"].get<int>() == 11);
    
    data = simulateEx(10, 20, 11);
    CAPTURE(data);
    CAPTURE(getTimeCourseSettings());
    json = nlohmann::json::parse(data);
    REQUIRE(json["recorded_steps"].get<int>() == 11);

    data = simulateEx(12, 30, 11);
    CAPTURE(data);
    CAPTURE(getTimeCourseSettings());
    json = nlohmann::json::parse(data);
    REQUIRE(json["recorded_steps"].get<int>() == 11);


}


TEST_CASE("Test stepsize in multiple runs", "[copasijs][multiple]")
{
    Instance instance;
    std::string model = loadFromFile(getTestFile("../example_files/oscli.xml"));

    
    nlohmann::ordered_json yaml;
    yaml["problem"]["OutputStartTime"] = 0;
    yaml["problem"]["Duration"] = 10;
    yaml["problem"]["StepSize"] = 1;

    auto data = simulateJSON(yaml);
    CAPTURE(data);
    CAPTURE(getTimeCourseSettings());
    auto json = nlohmann::json::parse(data);
    REQUIRE(json["recorded_steps"].get<int>() == 11);

    yaml["problem"]["OutputStartTime"] = 10;
    yaml["problem"]["Duration"] = 20;
    data = simulateJSON(yaml);
    CAPTURE(data);
    CAPTURE(getTimeCourseSettings());
    json = nlohmann::json::parse(data);
    REQUIRE(json["recorded_steps"].get<int>() == 11);

    yaml["problem"]["StepSize"] = 0.1;
    data = simulateJSON(yaml);
    CAPTURE(data);
    CAPTURE(getTimeCourseSettings());
    json = nlohmann::json::parse(data);
    REQUIRE(json["recorded_steps"].get<int>() == 101);
}

TEST_CASE("Load SBML Model", "[copasijs][sbml][setValue]")
{
    Instance instance;
    std::string model = loadFromFile(getTestFile("../example_files/oscli.xml"));
    REQUIRE(!model.empty());
    REQUIRE(model != "Error loading model");

    auto selectionList = getSelectionList();
    REQUIRE_THAT(selectionList, Catch::Matchers::Equals(std::vector<std::string>{"Time", "S1", "S2"}));
    auto selectionValues = getSelectionValues();
    REQUIRE(selectionValues.size() == 3);
    REQUIRE_THAT(selectionValues, Catch::Matchers::Approx(std::vector<double>{0, 0, 1}));

    // lets have a look at the time course settings
    auto timeCourseSettings = getTimeCourseSettings();
    CAPTURE(timeCourseSettings);

    // now simulate using onestep
    double time = 0;
    double stepSize = 1;
    double numSteps = 11;
    std::vector<double> timePoints;
    std::vector<double> xPoints;
    std::vector<double> yPoints;
    while (time < numSteps) {
        oneStep(time, stepSize);
        timePoints.push_back(time);
        auto values = getSelectionValues();
        xPoints.push_back(values[1]);
        yPoints.push_back(values[2]);
        time += stepSize;
    }
    REQUIRE(timePoints.size() == 11);
    REQUIRE_THAT(timePoints, Catch::Matchers::Approx(std::vector<double>{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10}));

    reset();

    // ensure that time is again 0
    selectionValues = getSelectionValues();
    REQUIRE(selectionValues.size() == 3);
    REQUIRE_THAT(selectionValues, Catch::Matchers::Approx(std::vector<double>{0, 0, 1}));

    // now run a simulation to look that the json format is in the expected format
    auto data = simulateEx(0, 10, 11);
    CAPTURE(data);
    auto json = nlohmann::json::parse(data);
    REQUIRE(json["titles"][0] == "Time");
    REQUIRE(json["columns"][0].size() == json["recorded_steps"].get<int>());

    reset();
    // now use setValue / getValue to change the value of S1
    double value = getValue("S1");
    CAPTURE(value);
    REQUIRE(value == 0);
    setValue("S1", 1);
    value = getValue("S1");
    CAPTURE(value);
    REQUIRE(value == 1);

    // now the global parameter J0_v0 that initially is 8
    value = getValue("J0_v0");
    CAPTURE(value);
    REQUIRE(value == 8);
    setValue("J0_v0", 10);
    value = getValue("J0_v0");
    CAPTURE(value);
    REQUIRE(value == 10);
    
    // and compartment that is initially 1
    value = getValue("compartment");
    CAPTURE(value);
    REQUIRE(value == 1);
    setValue("compartment", 2);
    value = getValue("compartment");
    CAPTURE(value);
    REQUIRE(value == 2.0);

    reset();
    value = getValue("S1");
    REQUIRE(value == 0.0);
    setValue("S1", 1);

    data = simulateEx(0, 10, 11);
    CAPTURE(data);
    json = nlohmann::json::parse(data);
    REQUIRE(json["titles"][0] == "Time");
    REQUIRE(json["titles"][1] == "S1");
    REQUIRE(json["columns"][0].size() == json["recorded_steps"].get<int>());
    REQUIRE(json["columns"][1][0] == 1.0);

    // reset again and check that the value is back to 0
    reset();
    data = simulateEx(0, 10, 11);
    CAPTURE(data);
    json = nlohmann::json::parse(data);
    REQUIRE(json["titles"][1] == "S1");
    REQUIRE(json["columns"][1][0] == 0.0);

    setValue("J0_v0", 8);

    // test difference between reset and restAll by changing the value of S1 and J0_v0
    setValue("S1", 1);
    setValue("J0_v0", 10);

    reset();
    // now S1 should be 0 and J0_v0 should be 10
    REQUIRE(getValue("S1") == 0.0);
    REQUIRE(getValue("J0_v0") == 10.0);

    // test changing the initial value, 
    setValue("[S1]_0", 1);

    // it should persist after reset
    reset();
    REQUIRE(getValue("[S1]_0") == Approx(1.0));
    REQUIRE(getValue("S1") == 1.0);

    // and be reset after resetAll
    resetAll();
    REQUIRE(getValue("[S1]_0") == 0.0);
    REQUIRE(getValue("S1") == 0.0);

    // and running reset after resetAll should not change the value
    reset();
    REQUIRE(getValue("S1") == 0.0);

    // now run resetAll
    setValue("S1", 1);
    setValue("J0_v0", 10);
    resetAll();
    // now S1 should be 0 and J0_v0 should be 8
    REQUIRE(getValue("S1") == 0.0);
    REQUIRE(getValue("J0_v0") == 8.0);

}


TEST_CASE("Load COVID Model", "[copasijs][slow]") 
{
    Instance instance;
    std::string model = loadFromFile(getTestFile("../example_files/covid.cps"));
    REQUIRE(!model.empty());
    REQUIRE(model != "Error loading model");

    auto selectionList = getSelectionList();
    REQUIRE_THAT(selectionList, Catch::Matchers::Equals(std::vector<std::string>{"Time", "S", "I", "R", "q"}));
    auto selectionValues = getSelectionValues();
    REQUIRE(selectionValues.size() == 5);
    REQUIRE_THAT(selectionValues, Catch::Matchers::Approx(std::vector<double>{0.0, 0.999999875, 0.000000125, 0.0, 0.012372199}));

    // lets have a look at the time course settings
    auto timeCourseSettings = getTimeCourseSettings();
    CAPTURE(timeCourseSettings);

    // now simulate using onestep
    double time = 0;
    double stepSize = 1;
    double numSteps = 11;
    std::vector<double> timePoints;
    std::vector<double> xPoints;
    std::vector<double> yPoints;
    while (time < numSteps) {
        oneStep(time, stepSize);
        timePoints.push_back(time);
        auto values = getSelectionValues();
        xPoints.push_back(values[1]);
        yPoints.push_back(values[2]);
        time += stepSize;
    }
    REQUIRE(timePoints.size() == 11);
    REQUIRE_THAT(timePoints, Catch::Matchers::Approx(std::vector<double>{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10}));

    reset();

    // ensure that time is again 0
    selectionValues = getSelectionValues();
    CAPTURE(selectionValues);
    REQUIRE(selectionValues.size() == 5);
    REQUIRE_THAT(selectionValues, Catch::Matchers::Approx(std::vector<double>{0.0, 0.999999875, 0.000000125, 0.0, 0.012372199}));

    // now run a simulation to look that the json format is in the expected format
    auto data = simulateEx(0, 10, 11);
    CAPTURE(data);
    auto json = nlohmann::json::parse(data);
    REQUIRE(json["titles"][0] == "Time");
    CAPTURE(json["titles"][0]);
    CAPTURE(json["titles"][0].size());
    REQUIRE(json["columns"][0].size() == json["recorded_steps"].get<int>());
}



TEST_CASE("Steadystate test", "[copasijs][steadystate]") 
{
    Instance instance;
    std::string model = loadFromFile(getTestFile("../example_files/brusselator.cps"));
    REQUIRE(!model.empty());
    REQUIRE(model != "Error loading model");

    auto selectionList = getSelectionList();
    REQUIRE_THAT(selectionList, Catch::Matchers::Equals(std::vector<std::string>{"Time", "X", "Y"}));
    auto selectionValues = getSelectionValues();
    REQUIRE(selectionValues.size() == 3);
    REQUIRE_THAT(selectionValues, Catch::Matchers::Approx(std::vector<double>{0, 3, 3}));

    // run to steady state
    double closeNess = steadyState();
    REQUIRE(closeNess < 0.1);

    // look at steady state values
    selectionValues = getSelectionValues();
    REQUIRE(selectionValues.size() == 3);
    REQUIRE_THAT(selectionValues, Catch::Matchers::Approx(std::vector<double>{0, 0.5, 6}));

    // get the jacobian
    auto jacobian = getJacobian();
    auto jac2d = getJacobian2D();    
    auto eigenValues = getEigenValues2D();

    REQUIRE(jac2d.size() == 2);

    jacobian = getJacobianReduced();
    jac2d = getJacobianReduced2D();
    eigenValues = getEigenValuesReduced2D();

    REQUIRE(jac2d.size() == 2);

    auto settings = getTaskSettings("Steady-State");
    REQUIRE(!settings.empty());
}


TEST_CASE("Test MCA", "[copasijs][mca]")
{
	Instance instance;
	std::string model = loadFromFile(getTestFile("../example_files/brusselator.cps"));
	REQUIRE(!model.empty());
	REQUIRE(model != "Error loading model");

	auto selectionList = getSelectionList();

	// add elasticities to selectionlist
	selectionList.push_back("CN=Root,Vector=TaskList[Metabolic Control Analysis],Method=MCA Method (Reder),Array=Scaled elasticities[(R1)][X]");
	selectionList.push_back("CN=Root,Vector=TaskList[Metabolic Control Analysis],Method=MCA Method (Reder),Array=Unscaled elasticities[(R1)][X]");
	selectionList.push_back("CN=Root,Vector=TaskList[Metabolic Control Analysis],Method=MCA Method (Reder),Array=Scaled concentration control coefficients[X][(R1)]");
	selectionList.push_back("CN=Root,Vector=TaskList[Metabolic Control Analysis],Method=MCA Method (Reder),Array=Unscaled concentration control coefficients[X][(R1)]");
	selectionList.push_back("CN=Root,Vector=TaskList[Metabolic Control Analysis],Method=MCA Method (Reder),Array=Scaled flux control coefficients[(R1)][(R1)]");
	selectionList.push_back("CN=Root,Vector=TaskList[Metabolic Control Analysis],Method=MCA Method (Reder),Array=Unscaled flux control coefficients[(R1)][(R1)]");

	setSelectionList(selectionList);

	auto result = simulateEx(0, 10, 11);

	auto result2d = getSimulationResults2D();

	REQUIRE(result2d.size() == 11);

  computeMca(true);

  auto selected = getSelectionValues();

  REQUIRE(selected.size() == 9);

  auto cccs = getConcentrationControlCoefficients(true);
  auto cccs2d = getConcentrationControlCoefficients2D(true);
  auto fccs = getFluxControlCoefficients(true);
  auto fccs2d = getFluxControlCoefficients2D(true);
  auto elasticities = getElasticities(true);
  auto elasticities2d = getElasticities2D(true);

  double dValue = getValue("EE(R1,X)");
  REQUIRE(dValue == dValue);
  dValue = getValue("uEE(R1,X)");
  REQUIRE(dValue == dValue);
  dValue = getValue("FCC(R1,R1)");
  REQUIRE(dValue == dValue);
  dValue = getValue("uFCC(R1,R1)");
  REQUIRE(dValue == dValue);
  dValue = getValue("CCC(X,R1)");
  REQUIRE(dValue == dValue);
  dValue = getValue("uCCC(X,R1)");
  REQUIRE(dValue == dValue);

  dValue = getValue("nonExistent(X,R1)");
  REQUIRE(dValue != dValue);
  dValue = getValue("uCCC(A,R1)");
	REQUIRE(dValue != dValue);

  std::string mcaResult = getMcaProtocol();
  REQUIRE(!mcaResult.empty());

  std::string settings = getMcaSettings();
  CAPTURE(settings);
  REQUIRE(!settings.empty());

  REQUIRE(setMcaSettings(settings));

}


TEST_CASE("Test Settings", "[copasijs][settings]")
{
    std::string settings = getTaskSettings("Time-Course");
    CAPTURE(settings);
    REQUIRE(!settings.empty());

    settings = getTaskSettings("Linear Noise Approximation");
    CAPTURE(settings);
    REQUIRE(!settings.empty());
}

TEST_CASE("Test Optimization", "[copasijs][optimization]")
{
    Instance instance;
    std::string model = loadFromFile(getTestFile("../example_files/HimmelblauFunction.cps"));
    REQUIRE(!model.empty());
    REQUIRE(model != "Error loading model");
    
    REQUIRE(runOptimization(true));

    auto optItems = getOptItems();
    CAPTURE(optItems);
    REQUIRE(!optItems.empty());

    auto optSolution = getOptSolution();
    CAPTURE(optSolution);
    REQUIRE(!optSolution.empty());

    auto optStatistic = getOptStatistic();
    CAPTURE(optStatistic);
    REQUIRE(!optStatistic.empty());

    auto optSettings = getOptSettings();
    CAPTURE(optSettings);
    REQUIRE(!optSettings.empty());
}

// The optimization objective as COPASI stores it (CN infix).
static std::string optObjectiveInfix()
{
  auto& dm = (*CRootContainer::getDatamodelList())[0];
  auto* task = dynamic_cast<COptTask*>(&(*dm.getTaskList())["Optimization"]);
  REQUIRE(task != nullptr);
  auto* problem = dynamic_cast<COptProblem*>(task->getProblem());
  REQUIRE(problem != nullptr);
  return problem->getObjectiveFunction();
}

static std::string optObjective()
{
  return nlohmann::ordered_json::parse(getOptSettings())["objective"].get<std::string>();
}

// Runs the optimization with "Current Solution Statistics": one evaluation of
// the objective at the start values, enough to show that the task is set up
// correctly. Returns the objective value.
static double runOptStatistics()
{
  REQUIRE(setOptSettings(R"({"method": {"name": "Current Solution Statistics"},
                             "problem": {"Randomize Start Values": false}})"));
  REQUIRE(runOptimization(true));
  return nlohmann::ordered_json::parse(getOptStatistic())["obj"].get<double>();
}

// The start values of the optimization items, in order.
static std::vector<double> optStartValues()
{
  std::vector<double> result;
  for (const auto& item : nlohmann::ordered_json::parse(getOptItems()))
    result.push_back(item["start"].get<double>());
  return result;
}

static std::string optMethodName()
{
  return nlohmann::ordered_json::parse(getOptSettings())["method"]["name"].get<std::string>();
}

static void loadOptModel(const std::string& file)
{
  std::string model = loadFromFile(getTestFile("../example_files/" + file));
  REQUIRE(!model.empty());
  REQUIRE(model != "Error loading model");
  getMessages(); // consume the load messages
}

static const std::string himmelblauCN = "CN=Root,Model=Himmelblau function";
static const std::string dacheauxModelCN = "CN=Root,Model=Stochasticity in Gene Expression with RNA folding";
static const std::string dacheauxObjective =
  "(sqrt(<CN=Root,Vector=TaskList[Linear Noise Approximation],Method=Linear Noise Approximation,Array=Covariance matrix[P][P]>)/"
  "<CN=Root,Model=Stochasticity in Gene Expression with RNA folding,Vector=Compartments[Cell],Vector=Metabolites[P],Reference=ParticleNumber>-0.12)^2";

// One test case per model: loading a model costs seconds in debug builds,
// and Catch2 runs a test case again for each SECTION.
TEST_CASE("setOptSettings on HimmelblauFunction.cps", "[copasijs][optimization][opt_settings]")
{
  Instance instance;
  loadOptModel("HimmelblauFunction.cps");

  // round trip; the getter writes exact display names (the objective uses
  // the initial value)
  auto before = getOptSettings();
  auto infixBefore = optObjectiveInfix();
  CAPTURE(before);
  REQUIRE(optObjective() == "{Values[Himmelblau function].InitialValue}");
  REQUIRE(setOptSettings(before));
  REQUIRE(getOptSettings() == before);
  REQUIRE(optObjectiveInfix() == infixBefore);

  // the objective is Himmelblau's function of the start values
  auto start = optStartValues();
  REQUIRE(start.size() == 2);
  double x = start[0], y = start[1];
  REQUIRE(runOptStatistics() == Approx(std::pow(x * x + y - 11, 2) + std::pow(x + y * y - 7, 2)).epsilon(1e-6));

  // invalid settings change nothing
  before = getOptSettings();
  infixBefore = optObjectiveInfix();

  REQUIRE_FALSE(setOptSettings(R"({"method": {"name": "No Such Method", "Swarm Size": 33}})"));
  REQUIRE(getMessages().find("No Such Method") != std::string::npos);
  REQUIRE_FALSE(setOptSettings(R"j({"method": {"name": "Deterministic (LSODA)"}})j"));
  // unknown name, together with a valid method change that must not be applied
  REQUIRE_FALSE(setOptSettings(R"({"method": {"name": "Particle Swarm"}, "objective": "{Values[nope]}"})"));
  REQUIRE(getMessages().find("Values[nope]") != std::string::npos);
  REQUIRE_FALSE(setOptSettings(R"({"objective": "{Values[x1]} +* 2"})"));
  REQUIRE_FALSE(setOptSettings(R"({"objective": "{Values[x1]"})"));
  REQUIRE_FALSE(setOptSettings(R"({"objective": "<CN=Root,Model=Himmelblau function,Vector=Values[nope],Reference=Value>"})"));
  REQUIRE_FALSE(setOptSettings(R"({"objective": 5})"));
  REQUIRE_FALSE(setOptSettings(R"({"subtask": "No Such Task"})"));
  REQUIRE_FALSE(setOptSettings(R"({"items": [{"name": "Values[nope]"}]})"));
  REQUIRE_FALSE(setOptSettings(R"({"maximize": "yes"})"));
  REQUIRE_FALSE(setOptSettings("not json"));

  REQUIRE(getOptSettings() == before);
  REQUIRE(optObjectiveInfix() == infixBefore);

  // switching the method applies the parameters to the new method
  REQUIRE(setOptSettings(R"({"method": {"name": "Particle Swarm", "Iteration Limit": 123}})"));
  auto settings = nlohmann::ordered_json::parse(getOptSettings());
  REQUIRE(settings["method"]["name"] == "Particle Swarm");
  REQUIRE(settings["method"]["Iteration Limit"] == 123);

  // parameters without a name change the current method
  REQUIRE(setOptSettings(R"({"method": {"Swarm Size": 33}})"));
  settings = nlohmann::ordered_json::parse(getOptSettings());
  REQUIRE(settings["method"]["name"] == "Particle Swarm");
  REQUIRE(settings["method"]["Swarm Size"] == 33);
  REQUIRE(settings["method"]["Iteration Limit"] == 123);

  // display names become CNs: a name without a reference is the value
  REQUIRE(setOptSettings(R"({"objective": "{Values[x1].InitialValue}^2+{Values[x2]}"})"));
  REQUIRE(optObjectiveInfix() ==
    "<" + himmelblauCN + ",Vector=Values[x1],Reference=InitialValue>^2+<" + himmelblauCN + ",Vector=Values[x2],Reference=Value>");
  REQUIRE(optObjective() == "{Values[x1].InitialValue}^2+{Values[x2]}");

  // CN infix is taken as is
  std::string infix = "<" + himmelblauCN + ",Vector=Values[x1],Reference=InitialValue>*2";
  nlohmann::ordered_json objective;
  objective["objective"] = infix;
  REQUIRE(setOptSettings(objective.dump()));
  REQUIRE(optObjectiveInfix() == infix);

  REQUIRE(setOptSettings(R"({"objective": "{Time}+1"})"));
  REQUIRE(optObjectiveInfix() == "<" + himmelblauCN + ",Reference=Time>+1");

  REQUIRE(setOptSettings(R"({"objective": ""})"));
  REQUIRE(optObjectiveInfix().empty());

  // a run evaluates the new objective
  REQUIRE(setOptSettings(R"({"objective": "({Values[x1].InitialValue}-1)^2+({Values[x2].InitialValue}-2)^2"})"));
  start = optStartValues();
  REQUIRE(runOptStatistics() == Approx(std::pow(start[0] - 1, 2) + std::pow(start[1] - 2, 2)).epsilon(1e-6));

  // problem keys; the explicit "maximize" wins over the problem group
  REQUIRE(setOptSettings(R"({"subtask": "Steady-State"})"));
  REQUIRE(nlohmann::ordered_json::parse(getOptSettings())["subtask"] == "Steady-State");

  REQUIRE(setOptSettings(R"({"problem": {"Maximize": false, "Randomize Start Values": true}, "maximize": true})"));
  settings = nlohmann::ordered_json::parse(getOptSettings());
  REQUIRE(settings["maximize"] == true);
  REQUIRE(settings["problem"]["Randomize Start Values"] == true);

  REQUIRE(setOptSettings(R"({"update_model": true, "items": [{"name": "Values[x1]", "lower": -1, "upper": 1, "start": 0.5}]})"));
  settings = nlohmann::ordered_json::parse(getOptSettings());
  REQUIRE(settings["update_model"] == true);
  REQUIRE(settings["items"].size() == 1);
  REQUIRE(settings["items"][0]["upper"] == 1.0);

  // problem parameters are also accepted at the top level
  REQUIRE(setOptSettings(R"({"Randomize Start Values": false})"));
  REQUIRE(nlohmann::ordered_json::parse(getOptSettings())["problem"]["Randomize Start Values"] == false);

  // getTaskSettings / setTaskSettings use the task's own functions
  REQUIRE(getTaskSettings("Optimization") == getOptSettings());
  REQUIRE(getTaskSettings("Metabolic Control Analysis") == getMcaSettings());
  REQUIRE(getTaskSettings("Linear Noise Approximation") == getLNASettings());

  REQUIRE(setTaskSettings("Optimization", R"({"objective": "{Values[x1].InitialValue}*2"})"));
  REQUIRE(optObjective() == "{Values[x1].InitialValue}*2");
  REQUIRE_FALSE(setTaskSettings("Optimization", R"({"objective": "{Values[nope]}"})"));
  REQUIRE(optObjective() == "{Values[x1].InitialValue}*2");

  // every task round-trips through the generic pair (this also checks that
  // each method's name passes the method check)
  auto& tasks = *(*CRootContainer::getDatamodelList())[0].getTaskList();
  for (const auto& task : tasks)
  {
    auto name = task.getObjectName();
    auto taskSettings = getTaskSettings(name);
    CAPTURE(name, taskSettings);
    REQUIRE(setTaskSettings(name, taskSettings));
    REQUIRE(getTaskSettings(name) == taskSettings);
  }

  // unknown method names, and methods of another task, fail without changes
  for (const std::string& name : { "Time-Course", "Metabolic Control Analysis", "Linear Noise Approximation", "Optimization" })
  {
    auto taskSettings = getTaskSettings(name);
    CAPTURE(name);
    REQUIRE_FALSE(setTaskSettings(name, R"({"update_model": true, "method": {"name": "No Such Method"}})"));
    REQUIRE(getMessages().find("No Such Method") != std::string::npos);
    REQUIRE(getTaskSettings(name) == taskSettings);
  }
  for (const std::string& name : { "Time-Course", "Metabolic Control Analysis", "Linear Noise Approximation" })
  {
    auto taskSettings = getTaskSettings(name);
    CAPTURE(name);
    // an optimization method
    REQUIRE_FALSE(setTaskSettings(name, R"({"update_model": true, "method": {"name": "Random Search"}})"));
    REQUIRE(getTaskSettings(name) == taskSettings);
  }

  // setMethod checks the same way
  auto timeCourse = getTaskSettings("Time-Course");
  REQUIRE_FALSE(setMethod("Time-Course", "No Such Method"));
  REQUIRE(getMessages().find("No Such Method") != std::string::npos);
  REQUIRE_FALSE(setMethod("Time-Course", "Random Search"));
  REQUIRE_FALSE(setMethod("No Such Task", "Random Search"));
  REQUIRE(getMessages().find("No Such Task") != std::string::npos);
  REQUIRE(getTaskSettings("Time-Course") == timeCourse);
  REQUIRE(setMethod("Optimization", "Random Search"));
  REQUIRE(optMethodName() == "Random Search");
}

TEST_CASE("setOptSettings species in the objective", "[copasijs][optimization][opt_settings]")
{
  Instance instance;
  loadOptModel("brusselator.cps");

  REQUIRE(setOptSettings(R"({"objective": "{[X]}-{[X]_0}+{Y.ParticleNumber}"})"));
  auto infix = optObjectiveInfix();
  CAPTURE(infix);
  REQUIRE(infix.find("Metabolites[X],Reference=Concentration>") != std::string::npos);
  REQUIRE(infix.find("Metabolites[X],Reference=InitialConcentration>") != std::string::npos);
  REQUIRE(infix.find("Metabolites[Y],Reference=ParticleNumber>") != std::string::npos);
  REQUIRE(optObjective() == "{[X]}-{[X]_0}+{Y.ParticleNumber}");

  // a species without a reference stands for its concentration
  REQUIRE(setOptSettings(R"({"objective": "{X}"})"));
  REQUIRE(optObjective() == "{[X]}");
}

TEST_CASE("setOptSettings task results in the objective", "[copasijs][optimization][opt_settings]")
{
  Instance instance;
  loadOptModel("Dacheaux2017.cps");

  const std::string display =
    "(sqrt({TaskList[Linear Noise Approximation].Covariance matrix[P][P]})/{P.ParticleNumber}-0.12)^2";

  REQUIRE(optObjectiveInfix() == dacheauxObjective);
  REQUIRE(optObjective() == display);
  REQUIRE(nlohmann::ordered_json::parse(getOptSettings())["subtask"] == "Linear Noise Approximation");

  // round trip
  auto before = getOptSettings();
  REQUIRE(setOptSettings(before));
  REQUIRE(getOptSettings() == before);
  REQUIRE(optObjectiveInfix() == dacheauxObjective);

  // the objective evaluates (the LNA subtask runs)
  double value = runOptStatistics();
  REQUIRE(std::isfinite(value));
  REQUIRE(value >= 0);

  // display, CN and mixed syntax give the same infix
  nlohmann::ordered_json settings;
  for (const std::string& objective : {
         display,
         dacheauxObjective,
         std::string("(sqrt(<CN=Root,Vector=TaskList[Linear Noise Approximation],Method=Linear Noise Approximation,Array=Covariance matrix[P][P]>)/{P.ParticleNumber}-0.12)^2") })
  {
    REQUIRE(setOptSettings(R"({"objective": ""})"));
    settings["objective"] = objective;
    REQUIRE(setOptSettings(settings.dump()));
    REQUIRE(optObjectiveInfix() == dacheauxObjective);
  }

  // unknown tasks and task objects are rejected
  REQUIRE_FALSE(setOptSettings(R"({"objective": "{TaskList[Nope].Covariance matrix[P][P]}"})"));
  REQUIRE_FALSE(setOptSettings(R"({"objective": "{TaskList[Linear Noise Approximation].No Such Matrix[P][P]}"})"));
  REQUIRE_FALSE(setOptSettings(R"({"objective": "{TaskList[Linear Noise Approximation].Covariance matrix[P]}"})"));
  REQUIRE_FALSE(setOptSettings(R"({"objective": "<CN=Root,Vector=TaskList[Linear Noise Approximation],Method=Linear Noise Approximation,Array=No Such Matrix[P][P]>"})"));
  REQUIRE(optObjectiveInfix() == dacheauxObjective);

  // task results exist only after the task has run: the CN of an element
  // that does not exist (yet) is built from the array and the indices
  settings["objective"] = "{TaskList[Linear Noise Approximation].Covariance matrix[Q][P]}";
  REQUIRE(setOptSettings(settings.dump()));
  REQUIRE(optObjectiveInfix() ==
    "<CN=Root,Vector=TaskList[Linear Noise Approximation],Method=Linear Noise Approximation,Array=Covariance matrix[Q][P]>");
  REQUIRE(optObjective() == settings["objective"].get<std::string>());
}

TEST_CASE("Test Parameter Estimation with error", "[copasijs][parameter_estimation]")
{
  Instance instance;
  std::string model = loadFromFile(getTestFile("../example_files/brusselator.cps"));
  REQUIRE(!model.empty());
  REQUIRE(model != "Error loading model");

  REQUIRE(runParameterEstimation(true) == false);

  std::string messages = getMessages(0);
  CAPTURE(messages);
  REQUIRE(!messages.empty());
}


TEST_CASE("Test Parameter Estimation", "[copasijs][parameter_estimation]")
{
    Instance instance;
    std::string model = loadFromFile(getTestFile("../example_files/LM-test1.cps"));
    REQUIRE(!model.empty());
    REQUIRE(model != "Error loading model");

    REQUIRE(runParameterEstimation(true));

    auto fitItems = getFitItems();
    CAPTURE(fitItems);
    REQUIRE(!fitItems.empty());

    auto fitSolution = getFitSolution();
    CAPTURE(fitSolution);
    REQUIRE(!fitSolution.empty());

    auto fitStatistic = getFitStatistic();
    CAPTURE(fitStatistic);
    REQUIRE(!fitStatistic.empty());
}

TEST_CASE("Test editing of optItems", "[copasijs][parameter_estimation][items]")
{
  Instance instance;
  std::string model = loadCombineArchive(getTestFile("../example_files/schaber1.omex"));
  REQUIRE(!model.empty());
  REQUIRE(model != "Error loading model");

  auto fitItems = getFitItems();
  REQUIRE(!fitItems.empty());

  // now set the fit items to an empty array
  REQUIRE(setFitItems("[]"));

  // now it should have changed 
  auto newFitItems = getFitItems();
  REQUIRE(newFitItems == "[]");

  // now set the fit items back to the original
  REQUIRE(setFitItems(fitItems));

  // now it should have changed back
  auto restoredFitItems = getFitItems();
  REQUIRE(restoredFitItems == fitItems);

}

TEST_CASE("Fit items round trip affected experiments and bounds", "[copasijs][parameter_estimation][items]")
{
  using nlohmann::ordered_json;

  Instance instance;
  std::string model = loadFromFile(getTestFile("../example_files/LM-test1.cps"));
  REQUIRE(!model.empty());

  auto original = getFitItems();
  auto items = ordered_json::parse(original);
  REQUIRE(items.size() >= 2);

  // affected experiments are reported by name and must survive set/get
  bool hasAffected = false;
  for (auto& item : items)
    hasAffected |= !item["affected"].empty();
  REQUIRE(hasAffected);

  REQUIRE(setFitItems(original));
  CAPTURE(original, getFitItems());
  REQUIRE(getFitItems() == original);

  // infinite, CN and full-precision numeric bounds
  const std::string cnBound = items[1]["object_cn"].get<std::string>();
  items[0]["lower"] = "-inf";
  items[0]["upper"] = "inf";
  items[1]["lower"] = cnBound;
  items[1]["upper"] = 1.2345678912345678;
  REQUIRE(setFitItems(items.dump()));

  auto changed = ordered_json::parse(getFitItems());
  CAPTURE(changed.dump());
  REQUIRE(changed[0]["lower"] == "-inf");
  REQUIRE(changed[0]["upper"] == "inf");
  REQUIRE(changed[1]["lower"] == cnBound);
  REQUIRE(changed[1]["upper"].is_number());
  REQUIRE(changed[1]["upper"].get<double>() == 1.2345678912345678);
  REQUIRE(changed[0]["affected"] == items[0]["affected"]);

  // and feeding the result back in is a no-op
  auto changedText = changed.dump(getIndent());
  REQUIRE(setFitItems(changedText));
  REQUIRE(getFitItems() == changedText);
}

TEST_CASE("Fit items resolve bound names and round trip validation experiments", "[copasijs][parameter_estimation][items]")
{
  using nlohmann::ordered_json;

  Instance instance;
  std::string model = loadFromFile(getTestFile("../example_files/LM-test1.cps"));
  REQUIRE(!model.empty());

  // the example files have no validation experiments: add one through the COPASI API
  auto* dataModels = CRootContainer::getDatamodelList();
  REQUIRE(dataModels->size() > 0);
  auto& dataModel = (*dataModels)[dataModels->size() - 1];
  auto* task = dynamic_cast<CFitTask*>(&(*dataModel.getTaskList())["Parameter Estimation"]);
  REQUIRE(task != nullptr);
  auto* problem = dynamic_cast<CFitProblem*>(task->getProblem());
  REQUIRE(problem != nullptr);
  REQUIRE(problem->getExperimentSet().getExperimentCount() > 0);
  auto* validation = problem->getCrossValidationSet().addExperiment(*problem->getExperimentSet().getExperiment(0));
  REQUIRE(validation != nullptr);
  validation->setObjectName("Validation A");

  auto items = ordered_json::parse(getFitItems());
  REQUIRE(items.size() >= 2);
  REQUIRE(items[0]["affected_validation"].empty());

  // bounds given only by display name are resolved to CNs
  const std::string boundName = items[1]["name"].get<std::string>();
  const std::string boundCN = items[1]["object_cn"].get<std::string>();
  items[0].erase("lower");
  items[0]["lower_name"] = boundName;
  items[0]["upper"] = nullptr;
  items[0]["upper_name"] = boundName;
  items[0]["affected_validation"] = ordered_json::array({ "Validation A" });
  REQUIRE(setFitItems(items.dump()));

  auto changedText = getFitItems();
  auto changed = ordered_json::parse(changedText);
  CAPTURE(changedText);
  REQUIRE(changed[0]["lower"] == boundCN);
  REQUIRE(changed[0]["upper"] == boundCN);
  REQUIRE(changed[0]["lower_name"].is_string());
  REQUIRE(changed[0]["upper_name"] == changed[0]["lower_name"]);
  REQUIRE(changed[0]["affected_validation"] == ordered_json::array({ "Validation A" }));
  REQUIRE(changed[0]["affected"] == items[0]["affected"]);
  REQUIRE(!changed[1].contains("lower_name"));

  // the complete output round trips
  REQUIRE(setFitItems(changedText));
  REQUIRE(getFitItems() == changedText);

  // the reported name alone resolves to the same CN
  auto byName = changed;
  byName[0].erase("lower");
  byName[0].erase("upper");
  REQUIRE(setFitItems(byName.dump()));
  REQUIRE(getFitItems() == changedText);

  // an explicit CN takes precedence over a name
  byName = changed;
  byName[0]["lower_name"] = "does not exist";
  REQUIRE(setFitItems(byName.dump()));
  REQUIRE(getFitItems() == changedText);

  // a name that cannot be resolved is reported
  byName[0].erase("lower");
  REQUIRE_FALSE(setFitItems(byName.dump()));
}

TEST_CASE("Opt items and constraints round trip bounds", "[copasijs][optimization][items]")
{
  using nlohmann::ordered_json;

  Instance instance;
  std::string model = loadFromFile(getTestFile("../example_files/HimmelblauFunction.cps"));
  REQUIRE(!model.empty());

  auto items = ordered_json::parse(getOptItems());
  REQUIRE(!items.empty());
  REQUIRE(!items[0].contains("affected"));

  items[0]["lower"] = "-inf";
  items[0]["upper"] = "inf";
  REQUIRE(setOptItems(items.dump()));

  auto changed = ordered_json::parse(getOptItems());
  CAPTURE(changed.dump());
  REQUIRE(changed[0]["lower"] == "-inf");
  REQUIRE(changed[0]["upper"] == "inf");

  auto changedText = getOptItems();
  REQUIRE(setOptItems(changedText));
  REQUIRE(getOptItems() == changedText);

  // constraints share the same code path
  ordered_json constraints = ordered_json::array();
  constraints.push_back({
    {"object_cn", items[0]["object_cn"]},
    {"lower", "-inf"},
    {"upper", 5.5}
  });
  REQUIRE(setOptConstraints(constraints.dump()));

  auto constraintText = getOptConstraints();
  auto readBack = ordered_json::parse(constraintText);
  CAPTURE(constraintText);
  REQUIRE(readBack.size() == 1);
  REQUIRE(readBack[0]["lower"] == "-inf");
  REQUIRE(readBack[0]["upper"].get<double>() == 5.5);
  REQUIRE(!readBack[0].contains("start"));

  REQUIRE(setOptConstraints(constraintText));
  REQUIRE(getOptConstraints() == constraintText);

  REQUIRE(setOptConstraints("[]"));
  REQUIRE(getOptConstraints() == "[]");
}

TEST_CASE("Test PE omex", "[copasijs][parameter_estimation][omex]")
{
    Instance instance;
    std::string model = loadCombineArchive(getTestFile("../example_files/schaber1.omex"));
    REQUIRE(!model.empty());
    REQUIRE(model != "Error loading model");

    
    REQUIRE(runParameterEstimation(true));

    auto fitItems = getFitItems();
    CAPTURE(fitItems);
    REQUIRE(!fitItems.empty());

    auto fitSolution = getFitSolution();
    CAPTURE(fitSolution);
    REQUIRE(!fitSolution.empty());

    auto fitStatistic = getFitStatistic();
    CAPTURE(fitStatistic);
    REQUIRE(!fitStatistic.empty());

    auto fim = getFim();
    CAPTURE(fim);
    REQUIRE(!fim.empty());

    auto correlationMatrix = getCorrelationMatrix();
    CAPTURE(correlationMatrix);
    REQUIRE(!correlationMatrix.empty());

    auto fitSettings = getFitSettings();
    CAPTURE(fitSettings);
    REQUIRE(!fitSettings.empty());

    auto currentFit = getCurrentFit();
    CAPTURE(currentFit);
    REQUIRE(!currentFit.empty());
}

TEST_CASE("Test create model with event and simulate", "[copasijs][event]")
{
  Instance instance;
  std::string model = newModel();
  REQUIRE(!model.empty());

  std::string changedModel = applyModelChanges(R"({
     "species":[{"op":"create", "compartment":"v","initial_concentration":13.0,"name":"s1","type":"reactions"}],
     "compartments":[{"op":"create", "name":"v","size":1.0}],
     "events":[{"op":"create", "name":"e1","trigger":"{Time} > 1","assignments":"s1 = 2"}]
  })");

  REQUIRE(!changedModel.empty());

  auto json = nlohmann::json::parse(changedModel, nullptr, false, true);
  REQUIRE(json["status"] == "success");
  REQUIRE(json["events"][0]["name"] == "e1");
  REQUIRE(json["events"][0]["trigger"] == "{Time} > 1");
  REQUIRE(json["events"][0]["assignments"] == "s1 = 2");

}

TEST_CASE("Test access to data files", "[copasijs][parameter_estimation][data]")
{
  Instance instance;
  std::string model = loadFromFile(getTestFile("../example_files/LM-test1.cps"));
  REQUIRE(!model.empty());
  REQUIRE(model != "Error loading model");

	auto names = getExperimentNames();
  REQUIRE(!names.empty());
  auto expInfo = getExperimentDefinition(names[0]);
	REQUIRE(!expInfo.empty());

  auto data = getExperimentData(names[0]);
	REQUIRE(data.size() == 100);

  REQUIRE(runParameterEstimation(true));

  auto currentFit = getCurrentFit(false);
  CAPTURE(currentFit);
  REQUIRE(!currentFit.empty());

  // parse the fit
  auto fitJson = nlohmann::json::parse(currentFit);
  // get the exp_data for the first experiment
  auto expData = fitJson[0]["exp_data"].get<std::vector<std::vector<double>>>();;
  // vs the simulated data
  auto simData = fitJson[0]["simulated_data"].get<std::vector<std::vector<double>>>();
  // verify that the sizes match
  REQUIRE(expData.size() == simData.size());

  auto lastExp = expData[expData.size() - 1];
  auto lastSim = simData[simData.size() - 1];

  auto expData4 = fitJson[3]["exp_data"].get<std::vector<std::vector<double>>>();;
  auto simData4 = fitJson[3]["simulated_data"].get<std::vector<std::vector<double>>>();
  REQUIRE(expData4.size() == simData4.size());
  auto lastExp4 = expData4[expData4.size() - 1];
  auto lastSim4 = simData4[simData4.size() - 1];

}

namespace
{
// Returns a function that turns rows of (time, dependent, independent), as
// getExperimentData returns them, into the column layout of the data file
// given by the definition's mapping (LM-test1: one column of each role).
std::function<std::vector<std::vector<double>>(const std::vector<std::vector<double>>&)>
fileLayoutOf(const nlohmann::ordered_json& definition)
{
  const auto& mapping = definition["mapping"];
  int timeColumn = -1, dependentColumn = -1, independentColumn = -1;
  for (int column = 0; column < (int) mapping.size(); ++column)
  {
    const std::string role = mapping[column]["role"];
    if (role == "Time") timeColumn = column;
    else if (role == "dependent") dependentColumn = column;
    else if (role == "independent") independentColumn = column;
  }
  REQUIRE(mapping.size() == 3);
  REQUIRE(timeColumn >= 0);
  REQUIRE(dependentColumn >= 0);
  REQUIRE(independentColumn >= 0);

  return [=](const std::vector<std::vector<double>>& rows)
  {
    std::vector<std::vector<double>> result;
    for (const auto& row : rows)
    {
      std::vector<double> fileRow(3);
      fileRow[timeColumn] = row[0];
      fileRow[dependentColumn] = row[1];
      fileRow[independentColumn] = row[2];
      result.push_back(fileRow);
    }
    return result;
  };
}
}

TEST_CASE("Set experiment data", "[copasijs][parameter_estimation][data]")
{
  using nlohmann::ordered_json;

  Instance instance;
  std::string model = loadFromFile(getTestFile("../example_files/LM-test1.cps"));
  REQUIRE(!model.empty());

  auto names = getExperimentNames();
  REQUIRE(!names.empty());
  const std::string name = names[0];

  // getExperimentData returns time, dependent, independent; the file layout
  // follows the mapping columns
  auto toFileLayout = fileLayoutOf(ordered_json::parse(getExperimentDefinition(name)));

  auto original = getExperimentData(name);
  REQUIRE(original.size() == 100);
  REQUIRE(original[0].size() == 3);

  // fewer rows, and a value that needs more than 6 significant digits
  std::vector<std::vector<double>> expected(original.begin(), original.begin() + 10);
  expected[3][1] = 0.12345678901234567;

  const std::string fileName = getTestFile("../example_files/set-experiment-data.tmp.txt");
  REQUIRE(setExperimentData(name, fileName, toFileLayout(expected)));
  auto readBack = getExperimentData(name);
  REQUIRE(readBack.size() == expected.size());
  REQUIRE(readBack[3][1] == expected[3][1]);
  REQUIRE_THAT(readBack[9], Catch::Matchers::Equals(expected[9]));

  auto def = ordered_json::parse(getExperimentDefinition(name));
  REQUIRE(def["first_row"] == 1);
  REQUIRE(def["last_row"] == 10);

  // with a header row, the names are written first and no data row is lost
  auto* dataModels = CRootContainer::getDatamodelList();
  auto& dataModel = (*dataModels)[dataModels->size() - 1];
  auto* task = dynamic_cast<CFitTask*>(&(*dataModel.getTaskList())["Parameter Estimation"]);
  REQUIRE(task != nullptr);
  auto* problem = dynamic_cast<CFitProblem*>(task->getProblem());
  auto* experiment = problem->getExperimentSet().getExperiment(name);
  REQUIRE(experiment != nullptr);
  REQUIRE(experiment->setHeaderRow(1));

  REQUIRE(setExperimentData(name, fileName, toFileLayout(expected)));
  REQUIRE(experiment->getHeaderRow() == 1);
  readBack = getExperimentData(name);
  REQUIRE(readBack.size() == expected.size());
  REQUIRE_THAT(readBack[0], Catch::Matchers::Equals(expected[0]));

  // invalid input
  REQUIRE_FALSE(setExperimentData("does-not-exist", fileName, toFileLayout(expected)));
  REQUIRE_FALSE(setExperimentData(name, fileName, {}));

  std::remove(fileName.c_str());
}

TEST_CASE("Test current fit helpers", "[copasijs][parameter_estimation][current_fit]")
{
    Instance instance;
    std::string model = loadFromFile(getTestFile("../example_files/LM-test1.cps"));
    REQUIRE(!model.empty());
    REQUIRE(model != "Error loading model");

    REQUIRE(computeCurrentFitSolution());

    auto names = getExperimentNames();
    REQUIRE(!names.empty());

    REQUIRE(computeFitTrajectory("does-not-exist").empty());

    auto trajectory = computeFitTrajectory(names[0]);
    CAPTURE(trajectory);
    REQUIRE(!trajectory.empty());

    auto json = nlohmann::json::parse(trajectory);
    REQUIRE(json["name"] == names[0]);
    REQUIRE(json.contains("exp_data"));
    REQUIRE(json.contains("dependent_cn"));
    REQUIRE(json["dependent_cn"].size() >= 2);
    REQUIRE(json.contains("simulated_data"));
    REQUIRE(json["simulated_data"].size() > 0);

    auto currentFit = getCurrentFit(false);
    CAPTURE(currentFit);
    REQUIRE(!currentFit.empty());

    auto fitJson = nlohmann::json::parse(currentFit);
    REQUIRE(fitJson.is_array());
    REQUIRE(fitJson.size() == names.size());
    REQUIRE(fitJson[0].contains("simulated_data"));
    REQUIRE(fitJson[0]["simulated_data"].size() > 0);
}

TEST_CASE("Test Messages", "[copasijs][messages]")
{
    Instance instance;
    std::string model = loadFromFile("none-existing");
    REQUIRE(!model.empty());
    // the load error is in the result and stays readable through getMessages
    auto loadMessages = nlohmann::ordered_json::parse(model)["messages"].get<std::string>();
    REQUIRE(!loadMessages.empty());
    auto messages = getMessages();
    REQUIRE(messages == loadMessages);
    REQUIRE(getMessages().empty());
    CCopasiMessage(CCopasiMessage::WARNING, "random message to ignore 1");
    CCopasiMessage(CCopasiMessage::WARNING, "random message to ignore 2");

    int numMessages = CCopasiMessage::size();
    CCopasiMessage(CCopasiMessage::WARNING, "warning 1");
    CCopasiMessage(CCopasiMessage::WARNING, "warning 2");
    CCopasiMessage(CCopasiMessage::WARNING, "warning 3");
    CCopasiMessage(CCopasiMessage::WARNING, "warning 4");
    CCopasiMessage(CCopasiMessage::WARNING, "warning 5");
    messages = getMessages(numMessages + 3);
    REQUIRE(!messages.empty());
    messages = getMessages(numMessages, "warning 2");
    REQUIRE(!messages.empty());
    messages = getMessages();
    REQUIRE(!messages.empty());
}


TEST_CASE("applyModelChanges", "[copasijs][modelchanges]")
{
    using nlohmann::ordered_json;

    Instance instance;
    auto loaded = loadFromFile(getTestFile("../example_files/brusselator.cps"));
    auto info = ordered_json::parse(loaded);
    REQUIRE(info["status"] == "success");

    const std::string compartment = info["compartments"][0]["name"];
    const std::string reactionName = info["reactions"][0]["name"];

    SECTION("sparse update")
    {
        auto result = ordered_json::parse(applyModelChanges(R"({
          "species": [{ "name": "X", "initial_concentration": 5.0 }],
          "model": { "name": "Patched Brusselator" }
        })"));
        REQUIRE(result["status"] == "success");
        REQUIRE(result["model"]["name"] == "Patched Brusselator");
        bool found = false;
        for (auto& species : result["species"])
        {
            if (species["name"] == "X")
            {
                REQUIRE(species["initial_concentration"].get<double>() == Approx(5.0));
                found = true;
            }
        }
        REQUIRE(found);
    }

    SECTION("unknown name is an error")
    {
        auto result = ordered_json::parse(applyModelChanges(R"({
          "species": [{ "name": "does_not_exist", "initial_concentration": 1.0 }]
        })"));
        REQUIRE(result["status"] == "error");
        REQUIRE(!result["messages"].get<std::string>().empty());
    }

    SECTION("rename via new_name")
    {
        auto before = getSelectionList();
        REQUIRE(std::find(before.begin(), before.end(), "X") != before.end());

        auto result = ordered_json::parse(applyModelChanges(R"({
          "species": [{ "name": "X", "new_name": "Xrenamed" }]
        })"));
        REQUIRE(result["status"] == "success");
        bool renamed = false;
        bool oldName = false;
        for (auto& species : result["species"])
        {
            if (species["name"] == "Xrenamed")
                renamed = true;
            if (species["name"] == "X")
                oldName = true;
        }
        REQUIRE(renamed);
        REQUIRE(!oldName);

        auto selection = getSelectionList();
        REQUIRE(std::find(selection.begin(), selection.end(), "Xrenamed") != selection.end());
        REQUIRE(std::find(selection.begin(), selection.end(), "X") == selection.end());
        REQUIRE(std::find(selection.begin(), selection.end(), "Y") != selection.end());
    }

    SECTION("rename updates display-name selection entries")
    {
        setSelectionList({ "Time", "[X]", "Y" });
        auto result = ordered_json::parse(applyModelChanges(R"({
          "species": [{ "name": "X", "new_name": "Xrenamed" }]
        })"));
        REQUIRE(result["status"] == "success");

        auto selection = getSelectionList();
        REQUIRE(std::find(selection.begin(), selection.end(), "[Xrenamed]") != selection.end());
        REQUIRE(std::find(selection.begin(), selection.end(), "[X]") == selection.end());
        REQUIRE(std::find(selection.begin(), selection.end(), "Y") != selection.end());
    }

    SECTION("create species and reaction then simulate")
    {
        ordered_json spec;
        spec["op"] = "create";
        spec["name"] = "Z";
        spec["compartment"] = compartment;
        spec["initial_concentration"] = 1.0;
        ordered_json rxn;
        rxn["op"] = "create";
        rxn["name"] = "R_XZ";
        rxn["scheme"] = "X -> Z";
        rxn["reversible"] = false;
        ordered_json patch;
        patch["species"] = ordered_json::array({spec});
        patch["reactions"] = ordered_json::array({rxn});
        auto result = ordered_json::parse(applyModelChanges(patch.dump()));
        CAPTURE(result.dump());
        CAPTURE(info["compartments"].dump());
        REQUIRE(result["status"] == "success");
        bool foundZ = false;
        bool foundR = false;
        for (auto& species : result["species"])
            if (species["name"] == "Z")
                foundZ = true;
        for (auto& reaction : result["reactions"])
            if (reaction["name"] == "R_XZ")
                foundR = true;
        REQUIRE(foundZ);
        REQUIRE(foundR);

        auto selection = getSelectionList();
        REQUIRE(std::find(selection.begin(), selection.end(), "Z") != selection.end());

        auto sim = ordered_json::parse(simulateEx(0, 1, 3));
        REQUIRE(sim["status"] == "success");
    }

    SECTION("delete a reaction")
    {
        ordered_json patch;
        patch["reactions"] = ordered_json::array({
            { {"op", "delete"}, {"name", reactionName} }
        });
        auto result = ordered_json::parse(applyModelChanges(patch.dump()));
        CAPTURE(result.dump());
        REQUIRE(result["status"] == "success");
        for (auto& reaction : result["reactions"])
            REQUIRE(reaction["name"] != reactionName);
    }

    SECTION("deleted species is removed from the selection list")
    {
        auto before = getSelectionList();
        REQUIRE(std::find(before.begin(), before.end(), "Y") != before.end());

        auto result = ordered_json::parse(applyModelChanges(R"({
          "species": [{ "op": "delete", "name": "Y" }]
        })"));
        REQUIRE(result["status"] == "success");
        for (auto& species : result["species"])
            REQUIRE(species["name"] != "Y");

        auto selection = getSelectionList();
        REQUIRE(std::find(selection.begin(), selection.end(), "Y") == selection.end());
        REQUIRE(std::find(selection.begin(), selection.end(), "X") != selection.end());
    }

    SECTION("created fixed species is not added to the selection list")
    {
        ordered_json spec;
        spec["op"] = "create";
        spec["name"] = "FixedZ";
        spec["compartment"] = compartment;
        spec["initial_concentration"] = 1.0;
        spec["type"] = "fixed";
        ordered_json patch;
        patch["species"] = ordered_json::array({spec});
        auto result = ordered_json::parse(applyModelChanges(patch.dump()));
        REQUIRE(result["status"] == "success");

        auto selection = getSelectionList();
        REQUIRE(std::find(selection.begin(), selection.end(), "FixedZ") == selection.end());
    }

    SECTION("scheme-created species are added to the selection list")
    {
        ordered_json patch;
        ordered_json del;
        del["op"] = "delete";
        del["name"] = compartment;
        patch["compartments"] = ordered_json::array({del});
        ordered_json rxn;
        rxn["op"] = "create";
        rxn["name"] = "j0";
        rxn["scheme"] = "A -> B";
        patch["reactions"] = ordered_json::array({rxn});

        auto result = ordered_json::parse(applyModelChanges(patch.dump()));
        CAPTURE(result.dump());
        REQUIRE(result["status"] == "success");
        REQUIRE(!result["compartments"].empty());
        bool foundA = false;
        bool foundB = false;
        bool foundJ0 = false;
        for (auto& species : result["species"])
        {
            if (species["name"] == "A")
                foundA = true;
            if (species["name"] == "B")
                foundB = true;
        }
        for (auto& reaction : result["reactions"])
        {
            if (reaction["name"] == "j0")
                foundJ0 = true;
        }
        REQUIRE(foundA);
        REQUIRE(foundB);
        REQUIRE(foundJ0);

        auto selection = getSelectionList();
        CAPTURE(selection);
        REQUIRE(std::find(selection.begin(), selection.end(), "A") != selection.end());
        REQUIRE(std::find(selection.begin(), selection.end(), "B") != selection.end());
    }
}

TEST_CASE("Test GEPASI", "[copasijs][gepasi]")
{
    Instance instance;
    std::string model = loadFromFile(getTestFile("../example_files/YeastGlycolysis.gps"));
    REQUIRE(!model.empty());
    REQUIRE(model != "Error loading model");
    
    REQUIRE(runTask("Time-Course", true));

    std::string results = getSimulationResults();
    CAPTURE(results);
    REQUIRE(!results.empty());

}

TEST_CASE("Test LNA failure", "[copasijs][lna]")
{
  Instance instance;
  std::string model = loadCombineArchive(getTestFile("../example_files/Elowitz.omex"));
  REQUIRE(!model.empty());
  REQUIRE(model != "Error loading model");

  REQUIRE(runLNA(true) == false);

  std::string messages = getLNAResults(false);
  CAPTURE(messages);
  REQUIRE(!messages.empty());

}


TEST_CASE("Test LNA error", "[copasijs][lna]")
{
  Instance instance;
  std::string model = loadFromFile(getTestFile("../example_files/LM-test1.cps"));
  REQUIRE(!model.empty());
  REQUIRE(model != "Error loading model");

  REQUIRE(runLNA(true) == false);

  std::string messages = getMessages(0);

  std::string results = getLNAResults();
  CAPTURE(results);
  REQUIRE(!results.empty());

  // now convert and try again

  results = convertToIrreversible();
  CAPTURE(results);
  REQUIRE(!results.empty());

  REQUIRE(runLNA(true));
  results = getLNAResults();
  CAPTURE(results);
  REQUIRE(!results.empty());

  std::string settings = getLNASettings();
  CAPTURE(settings);
  REQUIRE(!settings.empty());

  REQUIRE(setLNASettings(settings));


}

TEST_CASE("Conserved moieties", "[copasijs][moieties]")
{
  using nlohmann::ordered_json;
  Instance instance;
  std::string model = loadFromFile(getTestFile("../example_files/MAPK-HF96-layout.cps"));
  REQUIRE(!model.empty());
  REQUIRE(model != "Error loading model");

  auto moieties = ordered_json::parse(getMoieties());
  CAPTURE(moieties.dump(2));
  REQUIRE(moieties.is_array());
  REQUIRE(!moieties.empty());

  for (const auto& m : moieties)
  {
    REQUIRE(m["dependent_species"].is_string());
    REQUIRE(!m["dependent_species"].get<std::string>().empty());
    REQUIRE(m["unit"] == "\xC2\xB5mol");
    // totals can be negative: members can have negative coefficients
    REQUIRE(std::isfinite(m["total_amount"].get<double>()));
    // the expression starts with the dependent species (coefficient 1)
    REQUIRE(m["expression"].get<std::string>().rfind(m["dependent_species"].get<std::string>(), 0) == 0);
    // particle numbers: amount in umol times Avogadro's number * 1e-6
    REQUIRE(std::abs(m["total_number"].get<double>() / m["total_amount"].get<double>() / 6.02214076e17 - 1) < 1e-6);
  }

  // the totals follow the initial values of the species
  const std::string dependent = moieties[0]["dependent_species"].get<std::string>();
  const double before = moieties[0]["total_amount"].get<double>();
  auto info = ordered_json::parse(getModelInfo());
  double concentration = 0;
  double volume = 0;
  for (const auto& sp : info["species"])
    if (sp["name"] == dependent)
    {
      concentration = sp["initial_concentration"].get<double>();
      for (const auto& c : info["compartments"])
        if (c["name"] == sp["compartment"])
          volume = c["initial_size"].get<double>();
    }
  REQUIRE(volume > 0);
  setValue(dependent, concentration + 1);
  moieties = ordered_json::parse(getMoieties());
  CAPTURE(moieties.dump(2));
  REQUIRE(std::abs(moieties[0]["total_amount"].get<double>() - (before + volume)) < 1e-9 * (before + volume));

  // a model without moieties
  newModel();
  REQUIRE(ordered_json::parse(getMoieties()) == ordered_json::array());
}

TEST_CASE("Lyapunov exponents", "[copasijs][lyapunov]")
{
  using nlohmann::ordered_json;
  Instance instance;
  std::string model = loadFromFile(getTestFile("../example_files/brusselator.cps"));
  REQUIRE(!model.empty());
  REQUIRE(model != "Error loading model");

  const std::string taskName = "Lyapunov Exponents";

  // no run yet
  auto results = ordered_json::parse(getLyapunovResults());
  REQUIRE(results["status"] == "error");
  REQUIRE(results["messages"] == "no results");

  // settings through the generic task settings
  auto settings = ordered_json::parse(getTaskSettings(taskName));
  CAPTURE(settings.dump(2));
  REQUIRE(settings["problem"].contains("ExponentNumber"));
  REQUIRE(settings["problem"].contains("DivergenceRequested"));
  REQUIRE(settings["problem"].contains("TransientTime"));
  REQUIRE(settings["method"]["name"] == "Wolf Method");
  REQUIRE(settings["method"].contains("Overall time"));

  // the model has 2 independent variables: 3 exponents (the file's setting) fail
  settings["problem"]["ExponentNumber"] = 3;
  settings["method"]["Overall time"] = 100.0;
  REQUIRE(setTaskSettings(taskName, settings.dump()));
  REQUIRE_FALSE(runLyapunov(true));
  results = ordered_json::parse(getLyapunovResults());
  CAPTURE(results.dump(2));
  REQUIRE(results["status"] == "error");
  REQUIRE(results["messages"].is_string());
  REQUIRE(!results["messages"].get<std::string>().empty());
  REQUIRE(results["messages"] != "no results");

  // a valid run
  settings["problem"]["ExponentNumber"] = 2;
  settings["problem"]["DivergenceRequested"] = true;
  REQUIRE(setTaskSettings(taskName, settings.dump()));
  auto roundTrip = ordered_json::parse(getTaskSettings(taskName));
  REQUIRE(roundTrip["problem"]["ExponentNumber"] == 2);
  REQUIRE(roundTrip["method"]["Overall time"] == 100.0);

  CCopasiMessage::clearDeque();
  REQUIRE(runLyapunov(true));
  results = ordered_json::parse(getLyapunovResults());
  CAPTURE(results.dump(2));
  REQUIRE(results["status"] == "success");
  REQUIRE(results["exponents"].size() == 2);
  double l1 = results["exponents"][0].get<double>();
  double l2 = results["exponents"][1].get<double>();
  REQUIRE(std::abs(l1) < 0.05);
  REQUIRE(l2 < 0);
  REQUIRE(std::abs(results["sum"].get<double>() - (l1 + l2)) < 1e-9);
  REQUIRE(results.contains("divergence"));
  REQUIRE(std::isfinite(results["divergence"].get<double>()));

  // without divergence the key is left out
  settings["problem"]["DivergenceRequested"] = false;
  settings["problem"]["ExponentNumber"] = 1;
  REQUIRE(setTaskSettings(taskName, settings.dump()));
  REQUIRE(runLyapunov(true));
  results = ordered_json::parse(getLyapunovResults());
  CAPTURE(results.dump(2));
  REQUIRE(results["status"] == "success");
  REQUIRE(results["exponents"].size() == 1);
  REQUIRE(!results.contains("divergence"));

  // an invalid method name is rejected
  ordered_json badMethod;
  badMethod["method"]["name"] = "No Such Method";
  REQUIRE_FALSE(setTaskSettings(taskName, badMethod.dump()));

  // loading a model clears the results
  model = loadFromFile(getTestFile("../example_files/brusselator.cps"));
  results = ordered_json::parse(getLyapunovResults());
  REQUIRE(results["status"] == "error");
  REQUIRE(results["messages"] == "no results");
}

TEST_CASE("Sensitivities", "[copasijs][sensitivities]")
{
  using nlohmann::ordered_json;
  Instance instance;
  std::string model = loadFromFile(getTestFile("../example_files/brusselator.cps"));
  REQUIRE(!model.empty());
  REQUIRE(model != "Error loading model");

  // no run yet
  auto results = ordered_json::parse(getSensitivityResults());
  REQUIRE(results["status"] == "error");
  REQUIRE(results["messages"] == "no results");

  // the file's settings: steady state, species concentrations by all parameters
  auto settings = ordered_json::parse(getTaskSettings("Sensitivities"));
  CAPTURE(settings.dump(2));
  REQUIRE(settings == ordered_json::parse(getSensitivitySettings()));
  REQUIRE(settings["sub_task"] == "Steady State");
  REQUIRE(settings["effect"] == "Non-Constant Concentrations of Species");
  REQUIRE(settings["cause"] == "All Parameter Values");
  REQUIRE(settings["secondary_cause"] == "Not Set");
  REQUIRE(settings["method"]["name"] == "Sensitivities Method");
  REQUIRE(settings["method"]["Delta factor"] == 0.001);
  REQUIRE(setTaskSettings("Sensitivities", settings.dump()));
  REQUIRE(ordered_json::parse(getSensitivitySettings()) == settings);

  auto indexOf = [](const ordered_json& dimension, const std::string& name) {
    auto names = dimension["names"].get<std::vector<std::string>>();
    auto it = std::find(names.begin(), names.end(), name);
    REQUIRE(it != names.end());
    return static_cast<size_t>(it - names.begin());
  };

  // steady state X = A k1(R1) / k1(R4), Y = k1(R3) B / (k1(R2) X):
  // scaled d[X]/d[A]_0 = 1, d[Y]/d[A]_0 = -1 (one dimension: the species)
  REQUIRE(setSensitivitySettings(R"({"sub_task": "Steady-State", "cause": "[A]_0"})"));
  REQUIRE(ordered_json::parse(getSensitivitySettings())["cause"] == "[A]_0");
  REQUIRE(runSensitivities(true));
  results = ordered_json::parse(getSensitivityResults());
  CAPTURE(results.dump(2));
  REQUIRE(results["status"] == "success");
  auto scaled = results["scaled"];
  REQUIRE(scaled["dimensions"].size() == 1);
  size_t x = indexOf(scaled["dimensions"][0], "[X]");
  size_t y = indexOf(scaled["dimensions"][0], "[Y]");
  REQUIRE_THAT(scaled["values"][x].get<double>(), Catch::Matchers::WithinAbs(1.0, 1e-3));
  REQUIRE_THAT(scaled["values"][y].get<double>(), Catch::Matchers::WithinAbs(-1.0, 1e-3));
  REQUIRE(results["unscaled"]["dimensions"].size() == 1);
  // summarized: the 2-norm over the effects, no dimension left
  REQUIRE(results["summarized"]["dimensions"].size() == 0);
  REQUIRE_THAT(results["summarized"]["values"].get<double>(), Catch::Matchers::WithinAbs(std::sqrt(2.0), 1e-3));

  // two dimensions: species x local parameters
  REQUIRE(setSensitivitySettings(R"({"cause": "Local Parameter Values"})"));
  REQUIRE(runSensitivities(true));
  results = ordered_json::parse(getSensitivityResults());
  CAPTURE(results.dump(2));
  scaled = results["scaled"];
  REQUIRE(scaled["dimensions"].size() == 2);
  x = indexOf(scaled["dimensions"][0], "[X]");
  y = indexOf(scaled["dimensions"][0], "[Y]");
  const std::vector<std::pair<std::string, std::pair<double, double>>> expected = {
    { "(R1).k1", { 1, -1 } }, { "(R2).k1", { 0, -1 } }, { "(R3).k1", { 0, 1 } }, { "(R4).k1", { -1, 1 } } };
  for (const auto& [parameter, xy] : expected)
  {
    CAPTURE(parameter);
    size_t p = indexOf(scaled["dimensions"][1], parameter);
    REQUIRE_THAT(scaled["values"][x][p].get<double>(), Catch::Matchers::WithinAbs(xy.first, 1e-3));
    REQUIRE_THAT(scaled["values"][y][p].get<double>(), Catch::Matchers::WithinAbs(xy.second, 1e-3));
  }
  REQUIRE(results["summarized"]["dimensions"].size() == 1);
  REQUIRE(results["summarized"]["values"].size() == 4);

  // three dimensions with a secondary cause (second derivatives)
  REQUIRE(setSensitivitySettings(R"({"secondary_cause": "Local Parameter Values"})"));
  REQUIRE(ordered_json::parse(getSensitivitySettings())["secondary_cause"] == "Local Parameter Values");
  REQUIRE(runSensitivities(true));
  results = ordered_json::parse(getSensitivityResults());
  scaled = results["scaled"];
  REQUIRE(scaled["dimensions"].size() == 3);
  REQUIRE(scaled["values"].size() == 2);
  REQUIRE(scaled["values"][0].size() == 4);
  REQUIRE(scaled["values"][0][0].size() == 4);
  REQUIRE(results["summarized"]["dimensions"].size() == 2);

  // "Not Set" removes the secondary cause
  REQUIRE(setSensitivitySettings(R"({"secondary_cause": "Not Set"})"));
  REQUIRE(ordered_json::parse(getSensitivitySettings())["secondary_cause"] == "Not Set");

  // a single effect: no summarized result
  REQUIRE(setSensitivitySettings(R"({"effect": "[X]", "cause": "[A]_0"})"));
  REQUIRE(runSensitivities(true));
  results = ordered_json::parse(getSensitivityResults());
  CAPTURE(results.dump(2));
  REQUIRE(results["scaled"]["dimensions"].size() == 0);
  REQUIRE_THAT(results["scaled"]["values"].get<double>(), Catch::Matchers::WithinAbs(1.0, 1e-3));
  REQUIRE(!results.contains("summarized"));

  // evaluation: the flux of R1 (k1 A) is proportional to A
  REQUIRE(setSensitivitySettings(R"({"sub_task": "Evaluation", "effect": "Concentration Fluxes of Reactions"})"));
  REQUIRE(runSensitivities(true));
  results = ordered_json::parse(getSensitivityResults());
  CAPTURE(results.dump(2));
  size_t r1 = indexOf(results["scaled"]["dimensions"][0], "(R1).Flux");
  REQUIRE_THAT(results["scaled"]["values"][r1].get<double>(), Catch::Matchers::WithinAbs(1.0, 1e-3));

  // a time series runs
  REQUIRE(setSensitivitySettings(R"({"sub_task": "Time-Course", "effect": "Non-Constant Concentrations of Species"})"));
  REQUIRE(ordered_json::parse(getSensitivitySettings())["sub_task"] == "Time Series");
  REQUIRE(runSensitivities(true));
  REQUIRE(ordered_json::parse(getSensitivityResults())["status"] == "success");

  // invalid settings fail and change nothing
  auto before = getSensitivitySettings();
  CCopasiMessage::clearDeque();
  REQUIRE_FALSE(setSensitivitySettings(R"({"sub_task": "Sometimes"})"));
  REQUIRE_FALSE(setSensitivitySettings(R"({"effect": "[NoSuchSpecies]"})"));
  REQUIRE_FALSE(setSensitivitySettings(R"({"effect": "Initial Concentrations"})"));
  REQUIRE(getMessages(0, "").find("not available as effect") != std::string::npos);
  REQUIRE_FALSE(setSensitivitySettings(R"({"cause": "[A]_0", "method": {"name": "No Such Method"}})"));
  REQUIRE_FALSE(setSensitivitySettings(R"({"effect": "Not Set"})"));
  REQUIRE(getMessages(0, "").find("the effect must be set") != std::string::npos);
  REQUIRE(getSensitivitySettings() == before);

  // the options list exactly the names the settings accept
  auto current = ordered_json::parse(getSensitivityOptions());
  REQUIRE(current["sub_task"] == "Time Series");
  REQUIRE(current["sub_tasks"].size() == 6);
  REQUIRE(ordered_json::parse(getSensitivityOptions("Steady-State"))["sub_task"] == "Steady State");
  REQUIRE(getSensitivityOptions("Sometimes") == "{}");
  REQUIRE(getMessages(0, "").find("not a valid sub_task") != std::string::npos);
  auto contains = [](const ordered_json& list, const std::string& name) {
    return std::find(list.begin(), list.end(), ordered_json(name)) != list.end();
  };
  for (const auto& subTask : current["sub_tasks"])
  {
    auto options = ordered_json::parse(getSensitivityOptions(subTask.get<std::string>()));
    CAPTURE(options.dump());
    REQUIRE(options["sub_task"] == subTask);
    REQUIRE(contains(options["effects"], "Single Object"));
    REQUIRE_FALSE(contains(options["effects"], "Not Set"));
    REQUIRE(contains(options["causes"], "Not Set"));
    REQUIRE(contains(options["causes"], "Single Object"));
    for (const char* key : { "effects", "causes" })
      for (const auto& name : options[key])
      {
        if (name == "Single Object")
          continue;
        ordered_json settings = { { "sub_task", subTask }, { key == std::string("effects") ? "effect" : "cause", name } };
        if (key == std::string("causes"))
          settings["secondary_cause"] = name;
        CAPTURE(settings.dump());
        REQUIRE(setSensitivitySettings(settings.dump()));
      }
  }
  auto steady = ordered_json::parse(getSensitivityOptions("Steady State"));
  REQUIRE(contains(steady["effects"], "Real part of eigenvalues of the reduced jacobian"));
  REQUIRE(contains(steady["causes"], "Local Parameter Values"));
  REQUIRE_FALSE(contains(steady["effects"], "Initial Concentrations"));
  REQUIRE(ordered_json::parse(getSensitivityOptions("Optimization"))["effects"] == ordered_json::array({ "Single Object" }));
  getMessages(0, "");

  // a failed run: parameter estimation without experiments
  REQUIRE(setSensitivitySettings(R"({"sub_task": "Parameter Estimation", "effect": "[X]"})"));
  REQUIRE_FALSE(runSensitivities(true));
  results = ordered_json::parse(getSensitivityResults());
  CAPTURE(results.dump(2));
  REQUIRE(results["status"] == "error");
  REQUIRE(!results["messages"].get<std::string>().empty());
  getMessages(0, "");

  // the next run works again
  REQUIRE(setSensitivitySettings(R"({"sub_task": "Steady State", "effect": "[X]", "cause": "[A]_0"})"));
  REQUIRE(runSensitivities(true));
  REQUIRE(ordered_json::parse(getSensitivityResults())["status"] == "success");

  // loading a model clears the results
  model = loadFromFile(getTestFile("../example_files/brusselator.cps"));
  REQUIRE(ordered_json::parse(getSensitivityResults())["messages"] == "no results");
}

TEST_CASE("Elementary flux modes", "[copasijs][efm]")
{
  using nlohmann::ordered_json;
  Instance instance;
  std::string model = loadFromFile(getTestFile("../example_files/brusselator.cps"));
  REQUIRE(!model.empty());
  REQUIRE(model != "Error loading model");

  // the sorted reaction names of a mode
  auto reactionSet = [](const ordered_json& mode) {
    std::vector<std::string> names;
    for (const auto& entry : mode["reactions"])
      names.push_back(entry["name"].get<std::string>());
    std::sort(names.begin(), names.end());
    return names;
  };
  auto findMode = [&](const ordered_json& modes, const std::vector<std::string>& names) -> ordered_json {
    for (const auto& mode : modes)
      if (reactionSet(mode) == names)
        return mode;
    return nullptr;
  };

  // R1: A -> X, R2: 2X + Y -> 3X, R3: B + X -> Y + D, R4: X -> E
  auto modes = ordered_json::parse(getElementaryFluxModes());
  CAPTURE(modes.dump(2));
  REQUIRE(modes.size() == 2);
  for (size_t i = 0; i < modes.size(); ++i)
  {
    REQUIRE(modes[i]["index"] == i);
    REQUIRE(modes[i]["reversible"] == false);
    REQUIRE(modes[i]["reaction_name"].size() == modes[i]["reactions"].size());
    for (const auto& entry : modes[i]["reactions"])
      REQUIRE(entry["coefficient"] == 1.0);
  }

  auto ae = findMode(modes, { "R1", "R4" });
  REQUIRE(!ae.is_null());
  REQUIRE(ae["net_reaction"] == "A -> E");
  REQUIRE(ae["internal_species"] == "X");

  auto bd = findMode(modes, { "R2", "R3" });
  REQUIRE(!bd.is_null());
  REQUIRE(bd["net_reaction"] == "B -> D");
  auto internal = bd["internal_species"].get<std::string>();
  REQUIRE((internal == "X, Y" || internal == "Y, X"));
  std::vector<std::string> lines = bd["reaction_name"].get<std::vector<std::string>>();
  std::sort(lines.begin(), lines.end());
  REQUIRE(lines == std::vector<std::string>{ "1 * R2", "1 * R3" });

  // repeated calls give the same result
  REQUIRE(ordered_json::parse(getElementaryFluxModes()) == modes);

  // an empty model has no modes
  newModel();
  REQUIRE(ordered_json::parse(getElementaryFluxModes()) == ordered_json::array());

  // the linear pathway X0 = S1 = S2 -> X1: one irreversible mode
  auto info = ordered_json::parse(applyModelChanges(R"({
    "model": { "name": "Linear pathway", "quantity_unit": "#" },
    "compartments": [{ "op": "create", "name": "cell", "size": 1 }],
    "species": [
      { "op": "create", "name": "X0", "compartment": "cell", "initial_concentration": 100, "type": "fixed" },
      { "op": "create", "name": "S1", "compartment": "cell", "initial_concentration": 0 },
      { "op": "create", "name": "S2", "compartment": "cell", "initial_concentration": 0 },
      { "op": "create", "name": "X1", "compartment": "cell", "initial_concentration": 0, "type": "fixed" }
    ],
    "reactions": [
      { "op": "create", "name": "v1", "scheme": "X0 = S1" },
      { "op": "create", "name": "v2", "scheme": "S1 = S2" },
      { "op": "create", "name": "v3", "scheme": "S2 -> X1" }
    ]
  })"));
  REQUIRE(info["status"] == "success");
  modes = ordered_json::parse(getElementaryFluxModes());
  CAPTURE(modes.dump(2));
  REQUIRE(modes.size() == 1);
  REQUIRE(reactionSet(modes[0]) == std::vector<std::string>{ "v1", "v2", "v3" });
  REQUIRE(modes[0]["reversible"] == false);
  REQUIRE(modes[0]["net_reaction"] == "X0 -> X1");

  // only reversible reactions: a reversible mode
  info = ordered_json::parse(applyModelChanges(R"({
    "reactions": [{ "op": "delete", "name": "v3" }, { "op": "create", "name": "v4", "scheme": "S2 = X1" }]
  })"));
  REQUIRE(info["status"] == "success");
  modes = ordered_json::parse(getElementaryFluxModes());
  CAPTURE(modes.dump(2));
  REQUIRE(modes.size() == 1);
  REQUIRE(reactionSet(modes[0]) == std::vector<std::string>{ "v1", "v2", "v4" });
  REQUIRE(modes[0]["reversible"] == true);
}

TEST_CASE("Parameter scan settings from a file", "[copasijs][scan]")
{
  using nlohmann::ordered_json;
  Instance instance;
  std::string model = loadFromFile(getTestFile("../example_files/Dacheaux2017.cps"));
  REQUIRE(!model.empty());
  REQUIRE(model != "Error loading model");

  auto settings = ordered_json::parse(getTaskSettings("Scan"));
  CAPTURE(settings.dump(2));
  REQUIRE(settings == ordered_json::parse(getScanSettings()));
  REQUIRE(settings["subtask"] == "Time-Course");
  REQUIRE(settings["scheduled"] == true);
  REQUIRE(settings["output_specification"] == ordered_json::array());
  REQUIRE(settings["continue_on_error"] == false);

  auto items = settings["scan_items"];
  REQUIRE(items.size() == 3);
  REQUIRE(items[0]["type"] == "scan");
  REQUIRE(items[0]["num_steps"] == 8);
  REQUIRE(items[0]["log"] == true);
  REQUIRE(items[0]["min"] == 0.01);
  REQUIRE(items[0]["max"] == 100.0);
  REQUIRE(items[0]["item"] == "Values[Keq_F].InitialValue");
  REQUIRE(items[0]["values"] == ordered_json::array());
  REQUIRE(items[0]["use_values"] == false);
  REQUIRE(items[1]["item"] == "Values[k_fo].InitialValue");
  REQUIRE(items[2]["type"] == "repeat");
  REQUIRE(items[2]["num_steps"] == 500);
  REQUIRE(!items[2].contains("item"));
  REQUIRE(ordered_json::parse(getScanItems()) == items);

  // round trip: setting what was read changes nothing
  REQUIRE(setTaskSettings("Scan", settings.dump()));
  REQUIRE(ordered_json::parse(getScanSettings()) == settings);

  // the display name wins over the CN read with it
  items[0]["item"] = "Values[k_fo].InitialValue";
  REQUIRE(setScanItems(items.dump()));
  auto changed = ordered_json::parse(getScanItems());
  REQUIRE(changed[0]["item"] == "Values[k_fo].InitialValue");
  REQUIRE(changed[0]["cn"] == items[1]["cn"]);

  // an entity name means its initial value; the CN alone works too
  ordered_json byEntity = { { "item", "Values[Keq_F]" }, { "min", 1.0 }, { "max", 2.0 } };
  ordered_json byCN = { { "type", "repeat" }, { "num_steps", 3 } };
  ordered_json onlyCN = { { "cn", settings["scan_items"][0]["cn"] }, { "values", { 1, 2.5 } } };
  REQUIRE(setScanItems(ordered_json::array({ byEntity, byCN }).dump()));
  REQUIRE(addScanItem(onlyCN.dump()));
  changed = ordered_json::parse(getScanItems());
  CAPTURE(changed.dump(2));
  REQUIRE(changed.size() == 3);
  REQUIRE(changed[0]["item"] == "Values[Keq_F].InitialValue");
  REQUIRE(changed[0]["type"] == "scan");
  REQUIRE(changed[1]["num_steps"] == 3);
  REQUIRE(changed[2]["values"] == ordered_json::array({ 1.0, 2.5 }));
  REQUIRE(changed[2]["use_values"] == true);
}

TEST_CASE("Parameter scan runs", "[copasijs][scan]")
{
  using nlohmann::ordered_json;
  Instance instance;
  std::string model = loadFromFile(getTestFile("../example_files/brusselator.cps"));
  REQUIRE(!model.empty());
  REQUIRE(model != "Error loading model");

  // the steady state of the brusselator is X = A (all rate constants are 1)
  auto requireXEqualsA = [](const ordered_json& result) {
    auto a = result["columns"][0].get<std::vector<double>>();
    auto x = result["columns"][1].get<std::vector<double>>();
    REQUIRE(a.size() == x.size());
    for (size_t i = 0; i < a.size(); ++i)
      REQUIRE_THAT(x[i], Catch::Matchers::WithinRel(a[i], 1e-6));
  };
  const std::string output = R"(["[A]_0", "[X]"])";

  // a new subtask without output_specification gets COPASI's default: during
  // for a time course, none otherwise
  REQUIRE(setScanSettings(R"({"subtask": "Time-Course"})"));
  REQUIRE(ordered_json::parse(getScanSettings())["output_specification"] == ordered_json::array({ "During" }));
  REQUIRE(setScanSettings(R"({"output_specification": ["After"]})"));
  REQUIRE(setScanSettings(R"({"subtask": "Time-Course"})"));
  REQUIRE(ordered_json::parse(getScanSettings())["output_specification"] == ordered_json::array({ "After" }));

  ordered_json settings = {
    { "subtask", "Steady-State" },
    { "update_model", false },
    { "continue_on_error", false },
    { "scan_items", { { { "item", "[A]_0" }, { "values", { 0.5, 1, 2 } } } } },
  };
  REQUIRE(setScanSettings(settings.dump()));
  auto read = ordered_json::parse(getScanSettings());
  CAPTURE(read.dump(2));
  REQUIRE(read["subtask"] == "Steady-State");
  REQUIRE(read["output_specification"] == ordered_json::array());
  REQUIRE(read["scan_items"][0]["item"] == "[A]_0");
  REQUIRE(read["scan_items"][0]["use_values"] == true);
  REQUIRE(read["scan_items"][0]["values"] == ordered_json::array({ 0.5, 1.0, 2.0 }));

  // explicit values: one row per subtask run
  auto result = ordered_json::parse(runScan(output));
  CAPTURE(result.dump(2));
  REQUIRE(result["status"] == "success");
  REQUIRE(result["titles"] == ordered_json::array({ "[A]_0", "[X]" }));
  REQUIRE(result["recorded_steps"] == 3);
  REQUIRE(result["run_starts"] == ordered_json::array({ 0 }));
  REQUIRE_THAT(result["columns"][0].get<std::vector<double>>(), Catch::Matchers::Approx(std::vector<double>{ 0.5, 1, 2 }));
  requireXEqualsA(result);

  // items given only by display name (no CN) resolve; output may be CNs
  auto aCN = read["scan_items"][0]["cn"].get<std::string>();
  result = ordered_json::parse(runScan(ordered_json::array({ aCN, "[X]" }).dump()));
  CAPTURE(result.dump(2));
  REQUIRE(result["status"] == "success");
  REQUIRE(result["titles"][0] == aCN);
  REQUIRE_THAT(result["columns"][0].get<std::vector<double>>(), Catch::Matchers::Approx(std::vector<double>{ 0.5, 1, 2 }));
  requireXEqualsA(result);

  // a logarithmic interval scan: num_steps intervals, num_steps + 1 values
  REQUIRE(setScanItems(R"([{"type": "scan", "item": "[A]_0", "num_steps": 2, "min": 0.5, "max": 2, "log": true}])"));
  result = ordered_json::parse(runScan(output));
  CAPTURE(result.dump(2));
  REQUIRE(result["status"] == "success");
  REQUIRE_THAT(result["columns"][0].get<std::vector<double>>(), Catch::Matchers::Approx(std::vector<double>{ 0.5, 1, 2 }));
  requireXEqualsA(result);

  // a subtask run that fails (no steady state for A = 0.1) writes no row;
  // the scan goes on and reports it
  REQUIRE(setScanItems(R"([{"item": "[A]_0", "values": [0.1, 1]}])"));
  result = ordered_json::parse(runScan(output));
  CAPTURE(result.dump(2));
  REQUIRE(result["status"] == "success");
  REQUIRE(result["recorded_steps"] == 1);
  REQUIRE(result["messages"].get<std::string>().find("steady") != std::string::npos);
  getMessages(0, "");

  // nested items: for each repeat all values; random values within bounds
  REQUIRE(setScanItems(R"([{"type": "repeat", "num_steps": 3},
                           {"type": "scan", "item": "[A]_0", "values": [1, 2]}])"));
  result = ordered_json::parse(runScan(output));
  REQUIRE(result["recorded_steps"] == 6);
  REQUIRE_THAT(result["columns"][0].get<std::vector<double>>(), Catch::Matchers::Approx(std::vector<double>{ 1, 2, 1, 2, 1, 2 }));

  REQUIRE(setScanItems(R"([{"type": "repeat", "num_steps": 20},
                           {"type": "random", "item": "[A]_0", "min": 1, "max": 2, "distribution": "uniform"}])"));
  read = ordered_json::parse(getScanItems());
  REQUIRE(read[1]["distribution"] == "uniform");
  result = ordered_json::parse(runScan(output));
  CAPTURE(result.dump(2));
  REQUIRE(result["recorded_steps"] == 20);
  for (double a : result["columns"][0].get<std::vector<double>>())
  {
    REQUIRE(a >= 1.0);
    REQUIRE(a <= 2.0);
  }
  requireXEqualsA(result);

  // subtask output after each steady state: one row per run, each its own block
  REQUIRE(setScanSettings(R"({"output_specification": ["After"],
                              "scan_items": [{"item": "[A]_0", "values": [1, 2]}]})"));
  REQUIRE(ordered_json::parse(getScanSettings())["output_specification"] == ordered_json::array({ "After" }));
  result = ordered_json::parse(runScan(output));
  CAPTURE(result.dump(2));
  REQUIRE(result["recorded_steps"] == 2);
  REQUIRE(result["run_starts"] == ordered_json::array({ 0, 1 }));
  requireXEqualsA(result);

  // time course during each run: blocks of time points, each from time 0
  ordered_json timeCourse;
  timeCourse["problem"]["StepNumber"] = 10;
  timeCourse["problem"]["Duration"] = 1.0;
  timeCourse["problem"]["OutputStartTime"] = 0.0;
  REQUIRE(setTaskSettings("Time-Course", timeCourse.dump()));
  REQUIRE(setScanSettings(R"({"subtask": "Time-Course"})"));
  REQUIRE(ordered_json::parse(getScanSettings())["output_specification"] == ordered_json::array({ "During" }));
  result = ordered_json::parse(runScan(R"(["Time", "[X]"])"));
  CAPTURE(result.dump(2));
  REQUIRE(result["status"] == "success");
  auto starts = result["run_starts"].get<std::vector<size_t>>();
  REQUIRE(starts.size() == 2);
  REQUIRE(result["recorded_steps"] == 2 * starts[1]);
  auto time = result["columns"][0].get<std::vector<double>>();
  REQUIRE(time[0] == 0.0);
  REQUIRE(time[starts[1]] == 0.0);
  REQUIRE_THAT(time[starts[1] - 1], Catch::Matchers::WithinRel(1.0, 1e-9));

  // default output: the selection list
  result = ordered_json::parse(runScan(""));
  REQUIRE(result["status"] == "success");
  REQUIRE(result["titles"] == ordered_json(getSelectionList()));

  // parameter sets
  REQUIRE(setScanSettings(R"({"subtask": "Steady-State",
                              "scan_items": [{"parameter_sets": ["_initial_state"]}]})"));
  REQUIRE(ordered_json::parse(getScanSettings())["output_specification"] == ordered_json::array());
  read = ordered_json::parse(getScanItems());
  CAPTURE(read.dump(2));
  REQUIRE(read[0]["type"] == "parameter_set");
  REQUIRE(read[0]["num_steps"] == 1);
  REQUIRE(read[0]["parameter_sets"] == ordered_json::array({ "_initial_state" }));
  result = ordered_json::parse(runScan(output));
  REQUIRE(result["recorded_steps"] == 1);
  requireXEqualsA(result);

  // invalid settings fail and change nothing
  auto before = getScanSettings();
  CCopasiMessage::clearDeque();
  REQUIRE_FALSE(setScanSettings(R"({"subtask": "No Such Task"})"));
  REQUIRE(getMessages(0, "").find("not a valid subtask") != std::string::npos);
  REQUIRE_FALSE(setScanSettings(R"({"subtask": "Scan"})"));
  REQUIRE_FALSE(setScanSettings(R"({"subtask": "Elementary Flux Modes"})"));
  REQUIRE_FALSE(setScanSettings(R"({"scan_items": [{"item": "[NoSuchSpecies]_0"}]})"));
  REQUIRE_FALSE(setScanSettings(R"({"scan_items": [{"type": "bogus"}]})"));
  REQUIRE_FALSE(setScanSettings(R"({"scan_items": [{"type": "random", "item": "[A]_0", "distribution": "cauchy"}]})"));
  REQUIRE_FALSE(setScanSettings(R"({"scan_items": [{"parameter_sets": ["no such set"]}]})"));
  REQUIRE_FALSE(setScanSettings(R"({"output_specification": ["sometimes"]})"));
  REQUIRE_FALSE(addScanItem(R"({"item": "[A]_0", "values": "1 two"})"));
  REQUIRE(getScanSettings() == before);
  getMessages(0, "");

  // unknown output names
  result = ordered_json::parse(runScan(R"(["[A]_0", "nothing"])"));
  REQUIRE(result["status"] == "error");
  REQUIRE(result["messages"].get<std::string>().find("nothing") != std::string::npos);

  // a failed run (log scan over 0) reports the error; the next run works
  REQUIRE(setScanItems(R"([{"item": "[A]_0", "num_steps": 2, "min": 0, "max": 1, "log": true}])"));
  result = ordered_json::parse(runScan(output));
  CAPTURE(result.dump(2));
  REQUIRE(result["status"] == "error");
  REQUIRE(!result["messages"].get<std::string>().empty());
  getMessages(0, "");
  REQUIRE(setScanItems(R"([{"item": "[A]_0", "values": [3]}])"));
  result = ordered_json::parse(runScan(output));
  REQUIRE(result["status"] == "success");
  requireXEqualsA(result);
}


TEST_CASE("Review findings", "[copasijs][review]")
{
    using nlohmann::ordered_json;

    SECTION("empty selection survives getModelInfo")
    {
        Instance instance;
        auto loaded = ordered_json::parse(loadFromFile(getTestFile("../example_files/brusselator.cps")));
        REQUIRE(loaded["status"] == "success");

        setSelectionList({});
        REQUIRE(getSelectionList().empty());

        auto info = ordered_json::parse(getModelInfo());
        REQUIRE(info["status"] == "success");
        REQUIRE(getSelectionList().empty());
    }

    SECTION("setValue updates a local parameter")
    {
        Instance instance;
        auto loaded = ordered_json::parse(loadFromFile(getTestFile("../example_files/brusselator.cps")));
        REQUIRE(loaded["status"] == "success");

        auto names = getLocalParameterNames();
        REQUIRE(!names.empty());

        double before = getValue(names[0]);
        REQUIRE(before == before);
        setValue(names[0], before + 1.5);
        REQUIRE(getValue(names[0]) == Approx(before + 1.5));
    }

    SECTION("model info: initial and current compartment size, reaction fluxes")
    {
        Instance instance;
        auto loaded = ordered_json::parse(loadFromFile(getTestFile("../example_files/brusselator.cps")));
        REQUIRE(loaded["status"] == "success");
        const std::string compartment = loaded["compartments"][0]["name"];
        REQUIRE(loaded["compartments"][0].contains("initial_size"));
        REQUIRE(loaded["compartments"][0].contains("size"));

        // "initial_size" sets the initial size
        ordered_json patch;
        patch["compartments"] = ordered_json::array({ {{"name", compartment}, {"initial_size", 2.5}} });
        auto changed = ordered_json::parse(applyModelChanges(patch.dump()));
        CAPTURE(changed.dump());
        REQUIRE(changed["status"] == "success");
        REQUIRE(changed["compartments"][0]["initial_size"].get<double>() == Approx(2.5));

        // after a run the fluxes are those of the end state
        simulateEx(0, 10, 11);
        auto info = ordered_json::parse(getModelInfo());
        REQUIRE(info["status"] == "success");
        REQUIRE(!info["reactions"].empty());
        bool anyFlux = false;
        for (auto& reaction : info["reactions"])
        {
            CAPTURE(reaction.dump());
            REQUIRE(reaction["flux"].is_number());
            REQUIRE(reaction["particle_flux"].is_number());
            REQUIRE(reaction["flux"].get<double>() == Approx(getValue(reaction["name"].get<std::string>())));
            anyFlux = anyFlux || reaction["flux"].get<double>() != 0;
        }
        REQUIRE(anyFlux);
    }

    SECTION("renamed creates keep numeric values")
    {
        Instance instance;
        auto loaded = ordered_json::parse(loadFromFile(getTestFile("../example_files/brusselator.cps")));
        REQUIRE(loaded["status"] == "success");
        const std::string compartment = loaded["compartments"][0]["name"];

        ordered_json patch;
        patch["compartments"] = ordered_json::array({
            {{"op", "create"}, {"name", "hold"}, {"new_name", "vat"}, {"size", 4.5}}
        });
        patch["global_parameters"] = ordered_json::array({
            {{"op", "create"}, {"name", "ptemp"}, {"new_name", "kextra"}, {"initial_value", 7.25}}
        });
        patch["species"] = ordered_json::array({
            {{"op", "create"}, {"name", "stemp"}, {"new_name", "Zed"}, {"compartment", compartment}, {"initial_concentration", 3.5}}
        });

        auto result = ordered_json::parse(applyModelChanges(patch.dump()));
        CAPTURE(result.dump());
        REQUIRE(result["status"] == "success");

        bool foundVat = false;
        bool foundHold = false;
        for (auto& item : result["compartments"])
        {
            if (item["name"] == "vat")
            {
                // created with the older key "size": it sets the initial size
                REQUIRE(item["initial_size"].get<double>() == Approx(4.5));
                REQUIRE(item["size"].is_number());
                foundVat = true;
            }
            if (item["name"] == "hold")
                foundHold = true;
        }
        REQUIRE(foundVat);
        REQUIRE(!foundHold);

        bool foundParam = false;
        for (auto& item : result["global_parameters"])
        {
            if (item["name"] == "kextra")
            {
                REQUIRE(item["initial_value"].get<double>() == Approx(7.25));
                foundParam = true;
            }
        }
        REQUIRE(foundParam);

        bool foundSpecies = false;
        for (auto& item : result["species"])
        {
            if (item["name"] == "Zed")
            {
                REQUIRE(item["initial_concentration"].get<double>() == Approx(3.5));
                foundSpecies = true;
            }
        }
        REQUIRE(foundSpecies);
    }

    SECTION("failed apply keeps the element cache in sync")
    {
        Instance instance;
        auto loaded = ordered_json::parse(loadFromFile(getTestFile("../example_files/brusselator.cps")));
        REQUIRE(loaded["status"] == "success");

        auto result = ordered_json::parse(applyModelChanges(R"({
          "species": [
            { "op": "delete", "name": "Y" },
            { "name": "X", "expression": "@@@" }
          ]
        })"));
        CAPTURE(result.dump());
        REQUIRE(result["status"] == "error");

        auto cached = getFloatingSpeciesNames();
        auto info = ordered_json::parse(getModelInfo());
        std::vector<std::string> live;
        for (auto& species : info["species"])
        {
            if (species["type"] != "fixed")
                live.push_back(species["name"].get<std::string>());
        }
        REQUIRE_THAT(cached, Catch::Matchers::Equals(live));
        double x = getValue("X");
        REQUIRE(x == x);
    }

    SECTION("model info consumes pending messages")
    {
        Instance instance;
        auto loaded = ordered_json::parse(loadFromFile(getTestFile("../example_files/brusselator.cps")));
        REQUIRE(loaded["status"] == "success");

        clearMessages();
        CCopasiMessage(CCopasiMessage::WARNING, "review-token-message");
        auto info = ordered_json::parse(getModelInfo());
        REQUIRE(info["messages"].get<std::string>().find("review-token-message") != std::string::npos);
        REQUIRE(getMessages().find("review-token-message") == std::string::npos);
    }

    SECTION("MCA method setting round trips")
    {
        Instance instance;
        auto loaded = ordered_json::parse(loadFromFile(getTestFile("../example_files/brusselator.cps")));
        REQUIRE(loaded["status"] == "success");

        auto settings = ordered_json::parse(getMcaSettings());
        CAPTURE(settings.dump());
        REQUIRE(settings.contains("method"));
        REQUIRE(settings["method"].contains("Use Reder"));

        bool useReder = settings["method"]["Use Reder"].get<bool>();
        settings["method"]["Use Reder"] = !useReder;
        REQUIRE(setMcaSettings(settings.dump()));

        auto after = ordered_json::parse(getMcaSettings());
        REQUIRE(after["method"]["Use Reder"].get<bool>() == !useReder);
    }

    SECTION("LNA method setting round trips")
    {
        Instance instance;
        auto loaded = ordered_json::parse(loadFromFile(getTestFile("../example_files/brusselator.cps")));
        REQUIRE(loaded["status"] == "success");

        auto settings = ordered_json::parse(getLNASettings());
        CAPTURE(settings.dump());
        REQUIRE(settings.contains("method"));
        REQUIRE(settings["method"].contains("Resolution"));

        double resolution = settings["method"]["Resolution"].get<double>();
        settings["method"]["Resolution"] = resolution * 10;
        REQUIRE(setLNASettings(settings.dump()));

        auto after = ordered_json::parse(getLNASettings());
        REQUIRE(after["method"]["Resolution"].get<double>() == Approx(resolution * 10));
    }

    SECTION("experiment weight method names")
    {
        Instance instance;
        auto loaded = ordered_json::parse(loadFromFile(getTestFile("../example_files/LM-test1.cps")));
        REQUIRE(loaded["status"] == "success");

        auto names = getExperimentNames();
        REQUIRE(!names.empty());

        auto def = ordered_json::parse(getExperimentDefinition(names[0]));
        REQUIRE(def["weight_method"] == "Mean");

        def["weight_method"] = "Standard Deviation";
        REQUIRE(setExperimentDefinition(names[0], def.dump()));
        REQUIRE(ordered_json::parse(getExperimentDefinition(names[0]))["weight_method"] == "Standard Deviation");

        def["weight_method"] = "Mean";
        REQUIRE(setExperimentDefinition(names[0], def.dump()));
        REQUIRE(ordered_json::parse(getExperimentDefinition(names[0]))["weight_method"] == "Mean");

        def["weight_method"] = "Not A Method";
        REQUIRE_FALSE(setExperimentDefinition(names[0], def.dump()));
        REQUIRE(ordered_json::parse(getExperimentDefinition(names[0]))["weight_method"] == "Mean");
    }
}


TEST_CASE("Test Selection List", "[copasijs][selectionlist]")
{
    Instance instance;
    std::string model = loadFromFile(getTestFile("../example_files/brusselator.cps"));
    REQUIRE(!model.empty());
    REQUIRE(model != "Error loading model");
    auto selectionList = getSelectionList();
    auto selectedValues = getSelectionValues();
    REQUIRE(!selectionList.empty());
    // set a new selection list
    std::vector<std::string> newSelectionList = {"Time", "X", "R1", "(R1).k1", "X.Rate"};
    setSelectionList(newSelectionList);
    auto updatedSelectionList = getSelectionList();
    REQUIRE_THAT(updatedSelectionList, Catch::Matchers::Equals(newSelectionList));
    // now run a time course, checking, that the values are returned
    auto structure = simulate(false);
    auto results = getSimulationResults2D();


    // reset the selection list to the default
    resetSelectionList();
    auto resetSelectionList = getSelectionList();
    REQUIRE(resetSelectionList.size() == selectionList.size());
}

TEST_CASE("Unresolved selection entries are dropped", "[copasijs][selectionlist]")
{
    using nlohmann::ordered_json;
    Instance instance;
    REQUIRE(!loadFromFile(getTestFile("../example_files/brusselator.cps")).empty());

    // an unknown name between known ones, and an MCA name (resolved last)
    setSelectionList({ "Time", "[X]", "nonsense", "[Y]", "EE(R1,X)" });
    const std::vector<std::string> expected = { "Time", "[X]", "[Y]", "EE(R1,X)" };
    REQUIRE_THAT(getSelectionList(), Catch::Matchers::Equals(expected));
    REQUIRE(getSelectionValues().size() == expected.size());

    // titles, JSON columns, 2D rows and the matrix line up
    auto result = ordered_json::parse(simulateEx(0, 10, 11, true));
    REQUIRE(result["titles"].size() == expected.size());
    REQUIRE(result["columns"].size() == expected.size());
    auto rows = getSimulationResults2D();
    REQUIRE(rows.size() == 11);
    REQUIRE(rows[0].size() == expected.size());
    REQUIRE(getSimulationMatrixCols() == expected.size());
    for (size_t row = 0; row < rows.size(); ++row)
        for (size_t col = 0; col < 3; ++col)
        {
            CAPTURE(row, col);
            REQUIRE(result["columns"][col][row].get<double>() == rows[row][col]);
            REQUIRE(getSimulationMatrixData()[row * expected.size() + col] == rows[row][col]);
        }

    // the [Y] column holds Y, not a shifted column
    REQUIRE(result["titles"][2] == "[Y]");
    reset();
    setSelectionList({ "Time", "[Y]" });
    auto onlyY = ordered_json::parse(simulateEx(0, 10, 11, true));
    REQUIRE(onlyY["columns"][1] == result["columns"][2]);

    // only unknown names: an empty selection
    setSelectionList({ "nonsense", "also not there" });
    REQUIRE(getSelectionList().empty());
}

TEST_CASE("Validation experiments", "[copasijs][parameter_estimation][validation]")
{
  using nlohmann::ordered_json;
  Instance instance;

  // LM-test1-validation.cps is LM-test1.cps with Experiment_4 moved from the
  // experiments into the validation set, so its data is known
  REQUIRE(!loadFromFile(getTestFile("../example_files/LM-test1.cps")).empty());
  const auto experiment4 = getExperimentData("Experiment_4");
  REQUIRE(experiment4.size() == 100);

  // a model without validation experiments
  REQUIRE(getValidationNames().empty());
  REQUIRE(ordered_json::parse(getValidationDefinitions()).empty());
  REQUIRE(getValidationData("Experiment_4").empty());
  REQUIRE(computeCurrentFitSolution());
  REQUIRE(ordered_json::parse(getCurrentValidationFit(false)).empty());

  REQUIRE(!loadFromFile(getTestFile("../example_files/LM-test1-validation.cps")).empty());
  const std::string name = "Experiment_4";

  // no fit yet: no solution, so an empty result instead of an out of range
  // access (it used to abort)
  REQUIRE(getCurrentFit(false) == "[]");
  REQUIRE(getCurrentValidationFit(false) == "[]");

  SECTION("names and definitions")
  {
    REQUIRE_THAT(getValidationNames(), Catch::Matchers::Equals(std::vector<std::string>{ name }));
    auto experiments = getExperimentNames();
    REQUIRE(experiments.size() == 4);
    REQUIRE(std::find(experiments.begin(), experiments.end(), name) == experiments.end());

    auto definition = ordered_json::parse(getValidationDefinition(name));
    REQUIRE(definition["name"] == name);
    REQUIRE(definition["first_row"] == 405);
    REQUIRE(definition["last_row"] == 504);
    REQUIRE(definition["mapping"].size() == 3);
    REQUIRE(definition["weight"] == 1.0);
    REQUIRE(definition["threshold"] == 5);

    auto definitions = ordered_json::parse(getValidationDefinitions());
    REQUIRE(definitions.size() == 1);
    REQUIRE(definitions[0] == definition);

    // experiment definitions are unchanged: no validation settings
    REQUIRE(!ordered_json::parse(getExperimentDefinition("Experiment")).contains("weight"));

    // the names of the two sets do not mix
    REQUIRE(ordered_json::parse(getValidationDefinition("Experiment")).is_null());
    REQUIRE(ordered_json::parse(getExperimentDefinition(name)).is_null());
  }

  SECTION("data")
  {
    REQUIRE(getValidationData(name) == experiment4);
    auto dependentOnly = getValidationData(name, false);
    REQUIRE(dependentOnly.size() == 100);
    REQUIRE(dependentOnly[0].size() == 2);
    REQUIRE(getValidationData("Experiment").empty());
    REQUIRE(getExperimentData(name).empty());

    // round trip in the file layout
    auto toFileLayout = fileLayoutOf(ordered_json::parse(getValidationDefinition(name)));
    std::vector<std::vector<double>> expected(experiment4.begin(), experiment4.begin() + 10);
    expected[3][1] = 0.12345678901234567;
    const std::string fileName = getTestFile("../example_files/set-validation-data.tmp.txt");
    REQUIRE(setValidationData(name, fileName, toFileLayout(expected)));
    REQUIRE(getValidationData(name) == expected);
    REQUIRE(ordered_json::parse(getValidationDefinition(name))["last_row"] == 10);
    REQUIRE_FALSE(setValidationData("Experiment", fileName, toFileLayout(expected)));
    REQUIRE_FALSE(setValidationData(name, fileName, {}));

    // back to the original file
    REQUIRE_FALSE(setValidationFilename(name, getTestFile("../example_files/does-not-exist.txt")));
    auto definition = ordered_json::parse(getValidationDefinition(name));
    definition["first_row"] = 405;
    definition["last_row"] = 504;
    // the 10-row file is still in use: the rows are set, reading fails
    REQUIRE_FALSE(setValidationDefinition(name, definition.dump()));
    REQUIRE(ordered_json::parse(getValidationDefinition(name))["first_row"] == 405);
    REQUIRE(setValidationFilename(name, getTestFile("../example_files/mmspect3.txt")));
    REQUIRE(getValidationData(name) == experiment4);
    // the failed read left an error in COPASI's queue; it must not block the fit
    REQUIRE(computeCurrentFitSolution());
    std::remove(fileName.c_str());
  }

  SECTION("settings")
  {
    REQUIRE(ordered_json::parse(getValidationSettings()) == ordered_json::parse(R"({"weight": 1.0, "threshold": 5})"));
    REQUIRE(setValidationSettings(R"({"weight": 0.25})"));
    REQUIRE(setValidationSettings(R"({"threshold": 7})"));
    REQUIRE(ordered_json::parse(getValidationSettings()) == ordered_json::parse(R"({"weight": 0.25, "threshold": 7})"));
    REQUIRE_FALSE(setValidationSettings(R"({"weight": "heavy"})"));
    REQUIRE_FALSE(setValidationSettings(R"({"weight": 1.5})"));
    REQUIRE_FALSE(setValidationSettings(R"({"threshold": -1})"));
    REQUIRE_FALSE(setValidationSettings("not json"));
    REQUIRE_FALSE(setValidationSettings("[]"));

    // through the definition: fewer rows, and the set's settings
    auto definition = ordered_json::parse(getValidationDefinition(name));
    REQUIRE(definition["weight"] == 0.25);
    definition["last_row"] = 454;
    definition["weight"] = 0.5;
    definition["threshold"] = 3;
    REQUIRE(setValidationDefinition(name, definition.dump()));
    REQUIRE(getValidationData(name).size() == 50);
    REQUIRE(ordered_json::parse(getValidationSettings()) == ordered_json::parse(R"({"weight": 0.5, "threshold": 3})"));
    definition["weight"] = -1;
    REQUIRE_FALSE(setValidationDefinition(name, definition.dump()));
    definition["weight"] = 0.5;
    definition["first_row"] = 500;
    definition["last_row"] = 450;
    REQUIRE_FALSE(setValidationDefinition(name, definition.dump()));
    REQUIRE_FALSE(setValidationDefinition("Experiment", definition.dump()));
  }

  SECTION("fit")
  {
    REQUIRE(computeCurrentFitSolution());

    auto trajectory = ordered_json::parse(computeValidationTrajectory(name));
    REQUIRE(trajectory["name"] == name);
    // the validation experiment's data, not an experiment's
    REQUIRE(trajectory["exp_data"].get<std::vector<std::vector<double>>>() == getValidationData(name, false));
    REQUIRE(trajectory["simulated_data"].size() == 100);
    REQUIRE(computeValidationTrajectory("Experiment").empty());
    REQUIRE(computeFitTrajectory(name).empty());
    REQUIRE(computeValidationSteadyState("does-not-exist").empty());

    auto check = [&](const std::string& fitJson)
    {
      auto fit = ordered_json::parse(fitJson);
      REQUIRE(fit.size() == 1);
      REQUIRE(fit[0]["name"] == name);
      REQUIRE(fit[0]["exp_data"].get<std::vector<std::vector<double>>>() == getValidationData(name, false));
      REQUIRE(fit[0]["simulated_data"].size() == fit[0]["exp_data"].size());
    };
    check(getCurrentValidationFit(false));
    REQUIRE(ordered_json::parse(getCurrentFit(false)).size() == 4);

    // after a fit with the validation set
    REQUIRE(runParameterEstimation(true));
    check(getCurrentValidationFit(true));
  }
}

TEST_CASE("reset and resetAll after setValue and model changes", "[copasijs][reset]")
{
  // reset(): transient values (species and other values that change during a
  // run) back to the initial state; resetAll(): constants too. Both return to
  // the model as loaded or as last changed with applyModelChanges.
  using nlohmann::ordered_json;
  Instance instance;
  REQUIRE(!loadFromFile(getTestFile("../example_files/brusselator.cps")).empty());
  const double x0 = getValue("X");
  const std::string k = "(R1).k1";
  const double k0 = getValue(k);
  REQUIRE(k0 == Approx(1));

  auto apply = [](const ordered_json& patch)
  {
    auto result = ordered_json::parse(applyModelChanges(patch.dump()));
    CAPTURE(patch.dump(), result.dump());
    REQUIRE(result["status"] == "success");
  };
  // the value of X at the start of the next run (selection: Time, X, Y)
  auto nextRunStartsAt = []
  {
    simulateEx(0, 1, 2, false);
    return matrixRows().front()[1];
  };
  auto run = [] { simulateEx(0, 5, 2, false); };

  SECTION("a run, then reset")
  {
    run();
    REQUIRE(getValue("X") != Approx(x0));
    reset();
    REQUIRE(getValue("X") == Approx(x0));
  }

  SECTION("setValue on a species is transient")
  {
    setValue("X", 1);
    REQUIRE(nextRunStartsAt() == Approx(1));
    run();
    reset();
    REQUIRE(getValue("X") == Approx(x0));
    run();
    resetAll();
    REQUIRE(getValue("X") == Approx(x0));
  }

  SECTION("setValue on an initial condition is kept by reset, undone by resetAll")
  {
    setValue("[X]_0", 1);
    run();
    reset();
    REQUIRE(getValue("X") == Approx(1));
    run();
    resetAll();
    REQUIRE(getValue("X") == Approx(x0));
  }

  SECTION("updateInitialState: reset keeps the new initial state, resetAll undoes it")
  {
    run();
    const double xEnd = getValue("X");
    REQUIRE(xEnd != Approx(x0));
    updateInitialState();
    REQUIRE(getValue("[X]_0") == Approx(xEnd));
    // the initial time stays (the current time is the run's end time)
    auto info = ordered_json::parse(getModelInfo());
    REQUIRE(info["model"]["initial_time"].get<double>() == Approx(0));
    REQUIRE(nextRunStartsAt() == Approx(xEnd));
    run();
    reset();
    REQUIRE(getValue("X") == Approx(xEnd));
    resetAll();
    REQUIRE(getValue("X") == Approx(x0));
  }

  SECTION("updateInitialState and applyInitialState without update model")
  {
    // a run that does not update the model leaves the initial state alone
    auto runWithoutUpdate = []
    {
      ordered_json yaml;
      yaml["update_model"] = false;
      yaml["problem"]["Duration"] = 5;
      yaml["problem"]["StepNumber"] = 2;
      simulateYaml(yaml.dump(), false);
    };
    runWithoutUpdate();
    const double xEnd = getValue("X");
    REQUIRE(xEnd != Approx(x0));
    REQUIRE(getValue("[X]_0") == Approx(x0));

    applyInitialState();
    REQUIRE(getValue("X") == Approx(x0));
    REQUIRE(getValue("[X]_0") == Approx(x0));

    runWithoutUpdate();
    REQUIRE(getValue("X") == Approx(xEnd));
    updateInitialState();
    REQUIRE(getValue("[X]_0") == Approx(xEnd));
    applyInitialState();
    REQUIRE(getValue("X") == Approx(xEnd));
  }

  SECTION("setValue on a local parameter survives a run and reset, not resetAll")
  {
    setValue(k, 9);
    run();
    REQUIRE(getValue(k) == Approx(9));
    reset();
    REQUIRE(getValue(k) == Approx(9));
    resetAll();
    REQUIRE(getValue(k) == Approx(k0));
  }

  SECTION("applyModelChanges sets the initial values for reset and resetAll")
  {
    run();
    apply({{"species", {{{"name", "X"}, {"initial_concentration", 1}}}}});
    REQUIRE(nextRunStartsAt() == Approx(1));
    run();
    reset();
    REQUIRE(getValue("X") == Approx(1));
    run();
    resetAll();
    REQUIRE(getValue("X") == Approx(1));
  }

  SECTION("a compartment size change keeps the species' initial concentrations")
  {
    run();
    apply({{"compartments", {{{"name", "compartment"}, {"size", 2}}}}});
    reset();
    REQUIRE(getValue("X") == Approx(x0));
    run();
    resetAll();
    REQUIRE(getValue("X") == Approx(x0));
  }

  SECTION("an applyModelChanges value equal to the current one is still taken")
  {
    run();
    const double end = getValue("X");
    apply({{"species", {{{"name", "X"}, {"initial_concentration", end}}}}});
    run();
    reset();
    REQUIRE(getValue("X") == Approx(end));
  }

  SECTION("applyModelChanges on a local parameter")
  {
    apply({{"reactions", {{{"name", "R1"}, {"local_parameters", {{{"name", "k1"}, {"value", 5}}}}}}}});
    run();
    REQUIRE(getValue(k) == Approx(5));
    setValue(k, 9);
    resetAll();
    REQUIRE(getValue(k) == Approx(5));
  }

  SECTION("an unrelated applyModelChanges does not keep setValue changes or a run's end state")
  {
    setValue(k, 9);
    run();
    const double end = getValue("X");
    apply({{"global_parameters", {{{"op", "create"}, {"name", "unrelated"}, {"initial_value", 2}}}}});
    // the next run continues from the current state
    REQUIRE(nextRunStartsAt() == Approx(end).epsilon(1e-6));
    reset();
    REQUIRE(getValue("X") == Approx(x0));
    REQUIRE(getValue(k) == Approx(9));
    resetAll();
    REQUIRE(getValue(k) == Approx(k0));
    REQUIRE(getValue("unrelated") == Approx(2));
  }

  SECTION("created, renamed and deleted elements")
  {
    run();
    apply({
      {"species", {
        {{"op", "create"}, {"name", "Z"}, {"compartment", "compartment"}, {"initial_concentration", 7}},
        {{"name", "X"}, {"new_name", "X2"}},
        {{"op", "delete"}, {"name", "E"}}}},
      {"reactions", {{{"op", "create"}, {"name", "Zdecay"}, {"scheme", "Z ->"},
                      {"local_parameters", {{{"name", "k1"}, {"value", 1}}}}}}}});
    run();
    REQUIRE(getValue("Z") != Approx(7));
    reset();
    REQUIRE(getValue("Z") == Approx(7));
    REQUIRE(getValue("X2") == Approx(x0));
    run();
    resetAll();
    REQUIRE(getValue("Z") == Approx(7));
    REQUIRE(getValue("X2") == Approx(x0));
  }

  SECTION("a model built with newModel and applyModelChanges")
  {
    REQUIRE(ordered_json::parse(newModel())["status"] == "success");
    apply({
      {"compartments", {{{"op", "create"}, {"name", "cell"}, {"size", 1}}}},
      {"species", {
        {{"op", "create"}, {"name", "X0"}, {"compartment", "cell"}, {"initial_concentration", 10}, {"type", "fixed"}},
        {{"op", "create"}, {"name", "S1"}, {"compartment", "cell"}, {"initial_concentration", 0}}}},
      {"reactions", {{{"op", "create"}, {"name", "v1"}, {"scheme", "X0 = S1"},
                      {"local_parameters", {{{"name", "k1"}, {"value", 1}}, {{"name", "k2"}, {"value", 0.5}}}}}}}});
    run();
    REQUIRE(getValue("S1") > 1);
    reset();
    REQUIRE(getValue("S1") == Approx(0));
    run();
    resetAll();
    REQUIRE(getValue("S1") == Approx(0));
  }

  SECTION("convertToIrreversible is a model change")
  {
    REQUIRE(ordered_json::parse(newModel())["status"] == "success");
    apply({
      {"compartments", {{{"op", "create"}, {"name", "cell"}, {"size", 1}}}},
      {"species", {
        {{"op", "create"}, {"name", "X0"}, {"compartment", "cell"}, {"initial_concentration", 10}, {"type", "fixed"}},
        {{"op", "create"}, {"name", "S1"}, {"compartment", "cell"}, {"initial_concentration", 0}},
        {{"op", "create"}, {"name", "X1"}, {"compartment", "cell"}, {"initial_concentration", 0}, {"type", "fixed"}}}},
      {"reactions", {
        {{"op", "create"}, {"name", "v1"}, {"scheme", "X0 = S1"},
         {"local_parameters", {{{"name", "k1"}, {"value", 1}}, {{"name", "k2"}, {"value", 0.5}}}}},
        {{"op", "create"}, {"name", "v2"}, {"scheme", "S1 -> X1"},
         {"local_parameters", {{{"name", "k1"}, {"value", 3}}}}}}}});
    setValue("(v2).k1", 6);  // a constant changed before the conversion
    run();
    REQUIRE(getValue("S1") > 1);

    auto info = ordered_json::parse(convertToIrreversible());
    CAPTURE(info.dump());
    REQUIRE(info["status"] == "success");
    REQUIRE(getValue("(v1 (forward)).k1") == Approx(1));
    REQUIRE(getValue("(v1 (backward)).k1") == Approx(0.5));

    reset();
    REQUIRE(getValue("S1") == Approx(0));
    REQUIRE(getValue("(v2).k1") == Approx(6));
    run();
    resetAll();
    REQUIRE(getValue("S1") == Approx(0));
    REQUIRE(getValue("(v2).k1") == Approx(3));
  }
}


TEST_CASE("errors of a failed run stay readable through getMessages", "[copasijs][messages]")
{
  using nlohmann::ordered_json;
  Instance instance;
  REQUIRE(ordered_json::parse(newModel())["status"] == "success");
  auto patch = ordered_json{
    {"compartments", {{{"op", "create"}, {"name", "cell"}, {"size", 1}}}},
    {"species", {
      {{"op", "create"}, {"name", "X0"}, {"compartment", "cell"}, {"initial_concentration", 10}, {"type", "fixed"}},
      {{"op", "create"}, {"name", "S1"}, {"compartment", "cell"}, {"initial_concentration", 0}}}},
    {"reactions", {{{"op", "create"}, {"name", "v1"}, {"scheme", "X0 = S1"},
                    {"local_parameters", {{{"name", "k1"}, {"value", 1}}, {{"name", "k2"}, {"value", 0.5}}}}}}}};
  REQUIRE(ordered_json::parse(applyModelChanges(patch.dump()))["status"] == "success");

  // stochastic simulation needs irreversible reactions
  REQUIRE(setMethod("Time-Course", "Stochastic (Direct method)"));
  auto result = ordered_json::parse(simulateEx(0, 10, 3));
  REQUIRE(result["status"] == "error");
  const auto messages = getMessages();
  CAPTURE(messages);
  REQUIRE(messages.find("reversible") != std::string::npos);
  REQUIRE(messages == result["messages"].get<std::string>());
  REQUIRE(getMessages().empty());  // reading through the API empties the queue

  // the kept messages do not stop later runs
  REQUIRE(setMethod("Time-Course", "Deterministic (LSODA)"));
  REQUIRE(ordered_json::parse(simulateEx(0, 10, 3))["status"] == "success");

  // a failed model change keeps COPASI's messages too
  clearMessages();
  auto failed = ordered_json::parse(applyModelChanges(
    R"({"species":[{"name":"S1","initial_expression":"[X0] +* 2"}]})"));
  CAPTURE(failed.dump());
  REQUIRE(failed["status"] == "error");
  REQUIRE(getMessages().find("Parser error") != std::string::npos);
}

TEST_CASE("preserve setting for volume and unit changes", "[copasijs][preserve]")
{
  using nlohmann::ordered_json;
  Instance instance;
  struct RestoreDefault { ~RestoreDefault() { setPreserve("concentration"); } } restoreDefault;
  const auto brusselator = getTestFile("../example_files/brusselator.cps");

  auto initialX = [](const char* field)
  {
    const auto info = buildModelInfo();
    for (auto& s : info["species"])
      if (s["name"] == "X")
        return s[field].get<double>();
    return std::numeric_limits<double>::quiet_NaN();
  };
  auto apply = [](const ordered_json& patch)
  {
    auto result = ordered_json::parse(applyModelChanges(patch.dump()));
    CAPTURE(patch.dump(), result.dump());
    REQUIRE(result["status"] == "success");
  };
  auto nextRunStartsAt = []
  {
    simulateEx(0, 1, 2, false);
    return matrixRows().front()[1];
  };

  SECTION("setting")
  {
    REQUIRE(getPreserve() == "concentration");
    REQUIRE_FALSE(setPreserve("volume"));
    REQUIRE(getPreserve() == "concentration");
    REQUIRE(setPreserve("particle_number"));
    REQUIRE(!loadFromFile(brusselator).empty());
    REQUIRE(getPreserve() == "particle_number");  // survives a model load
  }

  for (const std::string preserve : {"concentration", "particle_number"})
  {
    const bool concentration = preserve == "concentration";

    DYNAMIC_SECTION("compartment size, after a run, preserve " << preserve)
    {
      REQUIRE(setPreserve(preserve));
      REQUIRE(!loadFromFile(brusselator).empty());
      const double x0 = getValue("X");
      simulateEx(0, 5, 2, false);
      const double end = initialX("initial_concentration");
      apply({{"compartments", {{{"name", "compartment"}, {"size", 2}}}}});
      REQUIRE(initialX("initial_concentration") == Approx(concentration ? end : end / 2));
      reset();
      REQUIRE(getValue("X") == Approx(concentration ? x0 : x0 / 2));
      resetAll();
      REQUIRE(getValue("X") == Approx(concentration ? x0 : x0 / 2));
    }

    DYNAMIC_SECTION("quantity unit, preserve " << preserve)
    {
      REQUIRE(setPreserve(preserve));
      REQUIRE(!loadFromFile(brusselator).empty());
      const double x0 = getValue("X");
      const double n0 = initialX("initial_particle_number");
      apply({{"model", {{"quantity_unit", "mol"}}}});  // from mmol
      REQUIRE(initialX("initial_concentration") == Approx(concentration ? x0 : x0 / 1000));
      REQUIRE(initialX("initial_particle_number") == Approx(concentration ? n0 * 1000 : n0));
      reset();
      REQUIRE(getValue("X") == Approx(concentration ? x0 : x0 / 1000));
    }

    DYNAMIC_SECTION("setValue on a compartment, preserve " << preserve)
    {
      REQUIRE(setPreserve(preserve));
      REQUIRE(!loadFromFile(brusselator).empty());
      const double x0 = getValue("X");
      setValue("compartment", 2);
      REQUIRE(nextRunStartsAt() == Approx(concentration ? x0 : x0 / 2));
      reset();  // keeps the size (a constant), the species return to their initial state
      REQUIRE(getValue("X") == Approx(concentration ? x0 : x0 / 2));
      resetAll();  // size back to 1
      REQUIRE(getValue("X") == Approx(x0));
    }
  }
}

// saveModel / loadCombineArchiveFromBytes

static size_t countTempArchives()
{
  size_t count = 0;
  std::error_code ec;
  for (auto& entry : std::filesystem::directory_iterator(std::filesystem::temp_directory_path(), ec))
  {
    const std::string name = entry.path().filename().string();
    if (name.rfind("copasijs-", 0) == 0 && name.size() > 5
        && name.compare(name.size() - 5, 5, ".omex") == 0)
      ++count;
  }
  return count;
}

// A .cps file names the time it was written; drop that line to compare saves.
static std::string withoutTimestamp(const std::string& cps)
{
  return std::regex_replace(cps, std::regex("<!-- generated with COPASI[^>]*-->"), "");
}

static bool containsText(const std::string& haystack, const std::string& needle)
{
  return haystack.find(needle) != std::string::npos;
}

TEST_CASE("saveModel writes COPASI, SBML and SED-ML and rejects invalid options", "[copasijs][save]")
{
  Instance instance;
  std::string model = loadFromFile(getTestFile("../example_files/brusselator.cps"));
  REQUIRE(!model.empty());
  const auto species = getFloatingSpeciesNames();
  const auto reactions = getReactionNames();
  const auto speciesIds = getFloatingSpeciesIds();
  const auto reactionIds = getReactionIds();
  REQUIRE(!species.empty());

  // default and explicit COPASI format; reload gives the same model
  const std::string cps = saveModel();
  CAPTURE(getMessages(0, ""));
  REQUIRE(cps.rfind("<?xml", 0) == 0);
  REQUIRE(containsText(cps, "<COPASI"));
  REQUIRE(withoutTimestamp(saveModel(R"({"type":"COPASI"})")) == withoutTimestamp(cps));

  // SBML: default L3V1, explicit L2V4
  const std::string sbml = saveModel(R"({"type":"sbml"})");
  CAPTURE(getMessages(0, ""));
  REQUIRE(containsText(sbml, "<sbml"));
  REQUIRE(containsText(sbml, R"(level="3")"));
  REQUIRE(containsText(sbml, R"(version="1")"));
  const std::string sbml24 = saveModel(R"({"type":"sbml","level":2,"version":4})");
  REQUIRE(containsText(sbml24, R"(level="2")"));
  REQUIRE(containsText(sbml24, R"(version="4")"));

  // SED-ML: default L1V4 with model.xml, explicit L1V3 and model location
  const std::string sedml = saveModel(R"({"type":"sedml"})");
  CAPTURE(getMessages(0, ""));
  REQUIRE(containsText(sedml, "<sedML"));
  REQUIRE(containsText(sedml, R"(level="1")"));
  REQUIRE(containsText(sedml, R"(version="4")"));
  REQUIRE(containsText(sedml, R"(source="model.xml")"));
  const std::string sedml13 = saveModel(
    R"({"type":"sedml","level":1,"version":3,"model_location":"brusselator.xml"})");
  REQUIRE(containsText(sedml13, R"(version="3")"));
  REQUIRE(containsText(sedml13, R"(source="brusselator.xml")"));
  // level / version are passed on as given; COPASI decides what it writes
  REQUIRE(containsText(saveModel(R"({"type":"sedml","version":5})"), R"(version="5")"));

  // saving does not change the model; text formats reload
  REQUIRE(getFloatingSpeciesNames() == species);
  REQUIRE(getFloatingSpeciesIds() == speciesIds);
  REQUIRE(getReactionIds() == reactionIds);
  REQUIRE(!loadModel(sbml).empty());
  REQUIRE(getFloatingSpeciesNames().size() == species.size());
  REQUIRE(getReactionNames().size() == reactions.size());
  REQUIRE(!loadModel(sbml24).empty());
  REQUIRE(getFloatingSpeciesNames().size() == species.size());
  REQUIRE(!loadModel(cps).empty());
  REQUIRE(getFloatingSpeciesNames() == species);
  REQUIRE(getReactionNames() == reactions);

  // invalid options (SBML level / version are checked by COPASI): empty
  // result and the reason in the messages
  for (const char* options : {
         R"({"type":"sbml","level":3,"version":3})",
         R"({"type":"sbml","level":4,"version":1})",
         R"({"type":"sbml","level":"3"})",
         R"({"type":"sedml","model_location":""})",
         R"({"type":"pdf"})",
         R"({"type":)",
         R"([1, 2])",
         R"({"type":"combine","include_copasi":false,"include_sbml":false})",
         R"({"type":"combine","include_sbml":false,"include_sedml":true})",
         R"({"type":"combine","include_data":"yes"})" })
  {
    CAPTURE(options);
    REQUIRE(saveModel(options).empty());
    const std::string messages = getMessages(0, "");
    CAPTURE(messages);
    REQUIRE(containsText(messages, "saveModel"));
  }

  // keys that do not apply to the type are ignored
  REQUIRE(withoutTimestamp(saveModel(R"({"type":"copasi","level":"x","include_sbml":false})"))
          == withoutTimestamp(saveModel()));
}

TEST_CASE("saveModel writes a COMBINE archive that loads from bytes with its fit", "[copasijs][save][parameter_estimation]")
{
  Instance instance;
  std::string model = loadFromFile(getTestFile("../example_files/LM-test1.cps"));
  REQUIRE(!model.empty());
  const size_t tempBefore = countTempArchives();

  const auto experiments = getExperimentNames();
  REQUIRE(!experiments.empty());
  std::vector<std::vector<std::vector<double>>> data;
  for (const auto& name : experiments)
    data.push_back(getExperimentData(name));
  const std::string fitItems = getFitItems();

  const std::string archive = saveModel(R"({"type":"combine"})");
  CAPTURE(getMessages(0, ""));
  REQUIRE(archive.size() > 4);
  REQUIRE(archive.compare(0, 4, std::string("PK\x03\x04", 4)) == 0);
  REQUIRE(containsText(archive, "mmspect3.txt"));
  REQUIRE(!containsText(archive, "sedml/simulation.xml"));
  REQUIRE(countTempArchives() == tempBefore);

  const std::string withoutData = saveModel(R"({"type":"combine","include_data":false})");
  REQUIRE(!withoutData.empty());
  REQUIRE(withoutData.size() < archive.size());
  REQUIRE(!containsText(withoutData, "mmspect3.txt"));

  const std::string withSedml = saveModel(
    R"({"type":"combine","include_sedml":true,"sedml_level":1,"sedml_version":3})");
  CAPTURE(getMessages(0, ""));
  REQUIRE(!withSedml.empty());
  REQUIRE(containsText(withSedml, "sedml/simulation.xml"));

  const std::string onlySbml = saveModel(
    R"({"type":"combine","include_copasi":false,"include_data":false,"level":2,"version":4})");
  REQUIRE(!onlySbml.empty());
  REQUIRE(!containsText(onlySbml, "copasi/model.cps"));
  REQUIRE(containsText(onlySbml, "sbml/model.xml"));

  // the exports leave the loaded fit working
  REQUIRE(setMethod("Parameter Estimation", "Current Solution Statistics"));
  REQUIRE(runParameterEstimation(true));
  REQUIRE(getExperimentData(experiments[0]) == data[0]);

  // load from bytes: same experiments and data, and the fit runs
  const std::string info = loadCombineArchiveFromBytes(archive);
  CAPTURE(info, getMessages(0, ""));
  REQUIRE(!containsText(info, R"("status": "error")"));
  REQUIRE(countTempArchives() == tempBefore);
  REQUIRE(getExperimentNames() == experiments);
  for (size_t i = 0; i < experiments.size(); ++i)
    REQUIRE(getExperimentData(experiments[i]) == data[i]);
  REQUIRE(getFitItems() == fitItems);
  REQUIRE(setMethod("Parameter Estimation", "Current Solution Statistics"));
  REQUIRE(runParameterEstimation(true));
  REQUIRE(!getFitStatistic().empty());

  // invalid bytes report an error
  const std::string bad = loadCombineArchiveFromBytes("not a zip file");
  REQUIRE(containsText(bad, R"("status": "error")"));
  REQUIRE(containsText(loadCombineArchiveFromBytes(""), R"("status": "error")"));
  REQUIRE(countTempArchives() == tempBefore);
}

#ifdef _MSC_VER
#include <crtdbg.h>
#include <cstdio>

// Debug builds of the MSVC runtime show a modal dialog for failed CRT/STL
// assertions (e.g. "vector subscript out of range") and for abort(). Report
// them on stderr and end the run instead, so a failure cannot block it.
static void reportInvalidParameter(const wchar_t* expression, const wchar_t* function,
  const wchar_t* file, unsigned int line, uintptr_t)
{
  std::fwprintf(stderr, L"invalid parameter: %ls in %ls (%ls:%u)\n",
    expression ? expression : L"?", function ? function : L"?", file ? file : L"?", line);
  std::abort();
}

static void reportFailuresOnStderr()
{
  for (int type : { _CRT_WARN, _CRT_ERROR, _CRT_ASSERT })
  {
    _CrtSetReportMode(type, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
    _CrtSetReportFile(type, _CRTDBG_FILE_STDERR);
  }
  _set_invalid_parameter_handler(reportInvalidParameter);
  _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
}
#endif

int main(int argc, char *argv[])
{
#ifdef _MSC_VER
  reportFailuresOnStderr();
#endif
  CRootContainer::init(0, NULL);

  int result = Catch::Session().run(argc, argv);

  CRootContainer::destroy();

  return result;
}
