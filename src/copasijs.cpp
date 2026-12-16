#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/bind.h>
using namespace emscripten;
#define COPASI_MAIN

#include <sys/resource.h>
#include <sys/time.h>
#include <errno.h>

extern "C" int getrusage(int who, struct rusage* usage)
{
  if (usage == nullptr)
  {
    errno = EFAULT;
    return -1;
  }

  // Accept the values COPASI uses.
  if (who != RUSAGE_SELF && who != RUSAGE_THREAD)
  {
    errno = EINVAL;
    return -1;
  }

  memset(usage, 0, sizeof(*usage));

  const double ms = emscripten_get_now();

  usage->ru_utime.tv_sec = static_cast<time_t>(ms / 1000.0);
  usage->ru_utime.tv_usec = static_cast<suseconds_t>(
    static_cast<long long>(ms * 1000.0) % 1000000);

  return 0;
}

#ifdef COPASIJS_EXCEPTION_DEBUG

#include <emscripten/emscripten.h>
#include <cstdio>

extern "C" void __real___cxa_throw(void*, void*, void (*)(void*));

extern "C" void __wrap___cxa_throw(void* ex, void* type, void (*dest)(void*))
{
  fprintf(stderr, "\n========== C++ exception thrown ==========\n");

  const char* stack = emscripten_run_script_string(R"(
        (new Error()).stack
    )");

  if (stack)
    fprintf(stderr, "%s\n", stack);

  __real___cxa_throw(ex, type, dest);
}

#endif

#endif

#include "copasijs.h"

#include <copasi/core/CDataContainer.h>

#include <copasi/utilities/CDirEntry.h>

#include <copasi/steadystate/CEigen.h>
#include <copasi/lyap/CLyapTask.h>
#include <copasi/lyap/CLyapProblem.h>
#include <copasi/scan/CScanTask.h>
#include <copasi/elementaryFluxModes/CEFMTask.h>
#include <copasi/elementaryFluxModes/CEFMProblem.h>
#include <copasi/elementaryFluxModes/CFluxMode.h>
#include <copasi/sensitivities/CSensTask.h>
#include <copasi/sensitivities/CSensProblem.h>
#include <copasi/model/CObjectLists.h>
#include <copasi/scan/CScanProblem.h>
#include <copasi/model/CMoiety.h>
#include <copasi/model/CMetabNameInterface.h>
#include <copasi/utilities/CUnit.h>
#include <regex>
#include <cstring>
#include <limits>
#include <cmath>
#include <sstream>
#include <algorithm>
#include <cctype>
#include <type_traits>
#include <set>
#include <map>
#include <optional>
#include <functional>
#include <filesystem>
#include <stdexcept>
#include <fstream>
#include <chrono>
#include <random>

#ifdef __cplusplus
#define EXTERN extern "C"
#else
#define EXTERN
#endif

using namespace std;
using namespace nlohmann;

// define a struct for information from model, containing ptr to CDataObject, SBML id string, and common name
struct CModelElement
{
  CDataObject* pObj;
  std::string sbmlId;
  CRegisteredCommonName cnInitial;
  CRegisteredCommonName cn;
  const double* pValue;
  const double* pRates = nullptr;
};

static CDataModel* pDataModel = nullptr;
static std::map<std::string, CModelElement> mFloatingSpecies = {};
static std::map<std::string, std::string> mFloatingSpeciesIdMap = {};
static std::vector<std::string> mFloatingSpeciesOrder = {};
static std::map<std::string, CModelElement> mBoundarySpecies = {};
static std::map<std::string, std::string> mBoundarySpeciesIdMap = {};
static std::vector<std::string> mBoundarySpeciesOrder = {};
static std::map<std::string, CModelElement> mCompartments = {};
static std::map<std::string, std::string> mCompartmentsIdMap = {};
static std::vector<std::string> mCompartmentOrder = {};
static std::map<std::string, CModelElement> mReactions = {};
static std::map<std::string, std::string> mReactionsIdMap = {};
static std::vector<std::string> mReactionOrder = {};
static std::map<std::string, CModelElement> mLocalParameters = {};
static std::vector<std::string> mLocalParameterOrder = {};
static std::map<std::string, CModelElement> mGlobalParameters = {};
static std::map<std::string, std::string> mGlobalParametersIdMap = {};
static std::vector<std::string> mGlobalParameterOrder = {};
static std::vector<std::string> mSelectionList = {};
static bool mHasCustomSelection = false;
static std::vector<const double*> mSelectedValues = {};
static CDataHandler* mpDataHandler = nullptr;
static CDataHandler* mpLastDataHandler = nullptr;
static bool mAutoUpdateModel = true;
static int mIndent = 2;
// what compartment size, quantity unit and Avogadro changes keep for species
static CCore::Framework mPreserve = CCore::Framework::Concentration;
static std::vector<double> mSimulationMatrix;
static size_t mSimulationMatrixRows = 0;
static size_t mSimulationMatrixCols = 0;
static bool mSimulationMatrixValid = false;
static bool mSimulationRecorded = false;

static void invalidateSimulationMatrix()
{
  mSimulationMatrix.clear();
  mSimulationMatrixRows = 0;
  mSimulationMatrixCols = 0;
  mSimulationMatrixValid = false;
  mSimulationRecorded = false;
}

static bool jsonHas(const ordered_json& j, const std::string& key)
{
  if (!j.contains(key))
    return false;
  const auto& v = j.at(key);
  if (v.is_null() || v.is_discarded())
    return false;
  if (v.is_object() || v.is_array() || v.is_string())
    return !v.empty();
  return true;
}

static std::string jsonError(const std::string& messages)
{
  ordered_json modelInfo;
  modelInfo["status"] = "error";
  modelInfo["messages"] = messages;
  return modelInfo.dump(mIndent);
}

static CModelElement* findElement(std::map<std::string, CModelElement>& map,
  const std::map<std::string, std::string>* idMap,
  const std::string& name)
{
  auto it = map.find(name);
  if (it == map.end() && idMap != nullptr)
  {
    auto idIt = idMap->find(name);
    if (idIt != idMap->end())
      it = map.find(idIt->second);
  }
  if (it == map.end())
    return nullptr;
  return &it->second;
}

template <typename T>
static T* getTaskPtr(const std::string& taskName)
{
  ensureModel();
  if (pDataModel == nullptr)
    return nullptr;
  auto* taskList = pDataModel->getTaskList();
  if (taskList == nullptr || taskList->getIndex(taskName) == C_INVALID_INDEX)
    return nullptr;
  return dynamic_cast<T*>(&(*taskList)[taskName]);
}

static std::vector<std::string> orderedIds(const std::vector<std::string>& order,
  const std::map<std::string, CModelElement>& map)
{
  std::vector<std::string> ids;
  ids.reserve(order.size());
  for (const auto& name : order)
  {
    auto it = map.find(name);
    ids.push_back(it != map.end() ? it->second.sbmlId : std::string());
  }
  return ids;
}

static std::vector<double> orderedValues(const std::vector<std::string>& order,
  const std::map<std::string, CModelElement>& map)
{
  std::vector<double> values;
  values.reserve(order.size());
  for (const auto& name : order)
  {
    auto it = map.find(name);
    if (it != map.end() && it->second.pValue != nullptr)
      values.push_back(*it->second.pValue);
    else
      values.push_back(std::numeric_limits<double>::quiet_NaN());
  }
  return values;
}

static CModelParameterSet* getNamedParameterSet(CModel* pModel, const std::string& name)
{
  if (pModel == nullptr)
    return nullptr;
  auto& sets = pModel->getModelParameterSets();
  auto idx = sets.getIndex(name);
  if (idx == C_INVALID_INDEX)
    return nullptr;
  return &sets[idx];
}

void _removeFixedElementsFromSet(CModelParameterGroup* group);

// Snapshots for reset() and resetAll(). A run writes its end state into the
// model's initial values (that is how the next run continues), so the model
// cannot say what to reset to; two parameter sets keep it:
// - "_initial_state": all values, for resetAll();
// - "_initial_state_variables_only": without fixed elements (constants and
//   local parameters), for reset().
// They are taken when a model is loaded or created, and rebased by
// applyModelChanges, which defines the model anew.
static const char* const kResetAllSnapshot = "_initial_state";
static const char* const kResetSnapshot = "_initial_state_variables_only";

// Replaces the named set with one holding the model's initial values.
static CModelParameterSet* newSnapshotFromModel(CModel* pModel, const std::string& name)
{
  auto& sets = pModel->getModelParameterSets();
  if (sets.getIndex(name) != C_INVALID_INDEX)
    sets.remove(name);
  auto* set = new CModelParameterSet(name);
  sets.add(set, true);
  set->createFromModel();
  return set;
}

// Calls fn(entry, reaction) for each value of a snapshot; reaction is the
// owning reaction for local parameters, otherwise null.
template <typename Fn>
static void forEachSnapshotValue(CModelParameterGroup& group, const CDataObject* pReaction, Fn&& fn)
{
  for (auto it = group.begin(); it != group.end(); ++it)
  {
    auto* p = *it;
    if (p == nullptr)
      continue;
    if (auto* pGroup = dynamic_cast<CModelParameterGroup*>(p))
    {
      forEachSnapshotValue(*pGroup,
        pGroup->getType() == CModelParameter::Type::Reaction ? pGroup->getObject() : pReaction, fn);
      continue;
    }
    fn(*p, pReaction);
  }
}

// Values are compared and copied as stored (particle numbers for species):
// the reset snapshot has no fixed compartments to convert concentrations
// with, and reset() applies particle numbers.
static constexpr CCore::Framework kSnapshotFramework = CCore::Framework::ParticleNumbers;

using SnapshotValues = std::map<const CDataObject*, double>;

static SnapshotValues snapshotValues(CModelParameterSet& set)
{
  SnapshotValues values;
  set.compile();
  forEachSnapshotValue(set, nullptr, [&](CModelParameter& p, const CDataObject*)
    {
      if (p.getObject() != nullptr)
        values[p.getObject()] = p.getValue(kSnapshotFramework);
    });
  return values;
}

// What a model change needs to rebase the snapshots, taken before it changes
// anything. Objects are matched by address, so renamed elements keep their
// values. The change records what it sets explicitly (markSetByModelChange);
// created elements count as set, which also keeps an address reused after a
// delete from being mistaken for the old element.
struct ResetReference
{
  SnapshotValues resetAll;  // the snapshots before the change
  SnapshotValues reset;
  std::set<const CDataObject*> created;
  std::set<const CDataObject*> set;
  // particle numbers per concentration unit of each species before the change
  std::map<const CDataObject*, double> speciesFactor;
};

// particle numbers per concentration unit: compartment size x quantity factor
static double speciesFactor(const CMetab& metab, const CModel& model)
{
  const auto* pCompartment = metab.getCompartment();
  return pCompartment != nullptr
    ? pCompartment->getInitialValue() * model.getQuantity2NumberFactor()
    : std::numeric_limits<double>::quiet_NaN();
}

static ResetReference captureResetReference(CModel* pModel)
{
  ResetReference reference;
  if (auto* set = getNamedParameterSet(pModel, kResetAllSnapshot))
    reference.resetAll = snapshotValues(*set);
  if (auto* set = getNamedParameterSet(pModel, kResetSnapshot))
    reference.reset = snapshotValues(*set);
  for (const auto& metab : pModel->getMetabolites())
    reference.speciesFactor[&metab] = speciesFactor(metab, *pModel);
  return reference;
}

// The reference a model change in progress records into (null otherwise).
static ResetReference* spRecordingReference = nullptr;

struct RecordModelChange
{
  explicit RecordModelChange(ResetReference& reference) { spRecordingReference = &reference; }
  ~RecordModelChange() { spRecordingReference = nullptr; }
};

static void markSetByModelChange(const CDataObject* pObject)
{
  if (spRecordingReference != nullptr && pObject != nullptr)
    spRecordingReference->set.insert(pObject);
}

// A new snapshot of the model after a change. Values the change set
// explicitly (and created elements) are taken from the model. Other values
// keep their reference: transient values (species, compartments and global
// quantities that change during a run) the initial condition from the reset
// snapshot, not a run's end state held in the model; constants the resetAll
// snapshot, so resetAll() still undoes setValue() changes made before. A
// species whose particle numbers per concentration changed (its compartment's
// size, the quantity unit, a move) keeps its reference concentration with
// preserve "concentration", its reference particle number otherwise.
static CModelParameterSet* rebasedSnapshot(CModel* pModel, const std::string& name, const ResetReference& reference)
{
  auto* set = newSnapshotFromModel(pModel, name);
  forEachSnapshotValue(*set, nullptr, [&](CModelParameter& p, const CDataObject* pReaction)
    {
      const CDataObject* pObject = p.getObject();
      if (pObject == nullptr || reference.created.count(pObject) != 0 || reference.set.count(pObject) != 0
          || (pReaction != nullptr && reference.created.count(pReaction) != 0))
        return;
      // reaction parameters mapped to a global quantity follow it
      if (p.getType() == CModelParameter::Type::ReactionParameter
          && p.getSimulationType() != CModelEntity::Status::FIXED)
        return;

      double scale = 1;
      const auto* pMetab = mPreserve == CCore::Framework::Concentration
        ? dynamic_cast<const CMetab*>(pObject) : nullptr;
      if (pMetab != nullptr)
      {
        auto before = reference.speciesFactor.find(pObject);
        const double after = speciesFactor(*pMetab, *pModel);
        if (before != reference.speciesFactor.end() && before->second > 0 && std::isfinite(after))
          scale = after / before->second;
      }

      const bool transient = p.getSimulationType() != CModelEntity::Status::FIXED;
      for (const auto* source : { transient ? &reference.reset : nullptr, &reference.resetAll })
      {
        if (source == nullptr)
          continue;
        auto old = source->find(pObject);
        if (old != source->end())
        {
          p.setValue(old->second * scale, kSnapshotFramework, false);
          return;
        }
      }
    });
  return set;
}

static void rebaseResetSnapshots(CModel* pModel, const ResetReference& reference)
{
  rebasedSnapshot(pModel, kResetAllSnapshot, reference);
  _removeFixedElementsFromSet(rebasedSnapshot(pModel, kResetSnapshot, reference));
}

struct DataHandlerInterfaceGuard
{
  CDataModel* dm = nullptr;
  CDataHandler* handler = nullptr;

  DataHandlerInterfaceGuard(CDataModel* d, CDataHandler* h) : dm(d), handler(h)
  {
    if (dm != nullptr && handler != nullptr)
      dm->addInterface(handler);
  }

  ~DataHandlerInterfaceGuard()
  {
    if (dm != nullptr && handler != nullptr)
      dm->removeInterface(handler);
  }
};

void setIndent(int indent)
{
  mIndent = indent;
}

int getIndent()
{
  return mIndent;
}

bool setPreserve(const std::string& value)
{
  if (value == "concentration")
    mPreserve = CCore::Framework::Concentration;
  else if (value == "particle_number")
    mPreserve = CCore::Framework::ParticleNumbers;
  else
    return false;
  return true;
}

std::string getPreserve()
{
  return mPreserve == CCore::Framework::Concentration ? "concentration" : "particle_number";
}

// Changes a compartment's initial size with change(). COPASI's refresh keeps
// the particle numbers of its species; with preserve "concentration" they keep
// their initial concentrations instead.
template <typename Fn>
static void changeCompartmentSize(CModel* pModel, CCompartment* compartment, Fn&& change)
{
  std::vector<std::pair<CMetab*, double>> kept;
  if (mPreserve == CCore::Framework::Concentration)
    for (auto& metab : compartment->getMetabolites())
      kept.emplace_back(&metab, metab.getInitialConcentration());

  change();

  for (auto& [pMetab, concentration] : kept)
  {
    auto* obj = pMetab->getInitialConcentrationReference();
    pModel->updateInitialValues(obj, false);
    pMetab->setInitialConcentration(concentration);
    pModel->updateInitialValues(obj, false);
  }
}

ordered_json convertGroupToJson(CCopasiParameterGroup* pGroup, bool basicOnly /* = true*/)
{
  ordered_json group = ordered_json::object();
  if (pGroup == nullptr)
    return group;

  for (size_t i = 0; i < pGroup->size(); ++i)
  {
    auto* param = pGroup->getParameter(i);
    if (param == nullptr || dynamic_cast<CCopasiParameterGroup*>(param) != nullptr || !param->isEditable() || (basicOnly && !param->isBasic()))
      continue;

    auto name = param->getObjectName();
    auto type = param->getType();
    switch (type)
    {
    case CCopasiParameter::Type::DOUBLE:
    case CCopasiParameter::Type::UDOUBLE:
      group[name] = param->getValue<C_FLOAT64>();
      break;
    case CCopasiParameter::Type::INT:
      group[name] = param->getValue<int>();
      break;
    case CCopasiParameter::Type::UINT:
      group[name] = param->getValue<unsigned C_INT32>();
      break;
    case CCopasiParameter::Type::BOOL:
      group[name] = param->getValue<bool>();
      break;
    case CCopasiParameter::Type::STRING:
      group[name] = param->getValue<std::string>();
      break;
    default:
      break;
    }
  }
  return group;
}

void setGroupFromJson(CCopasiParameterGroup* pGroup, ordered_json& settings)
{
  if (pGroup == nullptr)
    return;

  for (auto& el : settings.items())
  {
    auto* param = pGroup->getParameter(el.key());
    if (param == nullptr || dynamic_cast<CCopasiParameterGroup*>(param) != nullptr)
      continue;
    if (el.value().is_null() || el.value().empty())
      continue;

    try
    {
      auto type = param->getType();
      switch (type)
      {
      case CCopasiParameter::Type::DOUBLE:
      case CCopasiParameter::Type::UDOUBLE:
        if (el.value().is_number())
          param->setValue(el.value().get<double>());
        break;
      case CCopasiParameter::Type::INT:
        if (el.value().is_number())
          param->setValue(el.value().get<int>());
        break;
      case CCopasiParameter::Type::UINT:
        if (el.value().is_number())
          param->setValue(el.value().get<unsigned C_INT32>());
        break;
      case CCopasiParameter::Type::BOOL:
        if (el.value().is_boolean())
          param->setValue(el.value().get<bool>());
        break;
      case CCopasiParameter::Type::STRING:
        if (el.value().is_string())
          param->setValue(el.value().get<std::string>());
        break;
      default:
        break;
      }
    }
    catch (const std::exception&)
    {
      continue;
    }
  }
}

static CFitProblem* getFitProblem();

// Resolves a display name (e.g. "Values[k]", "[S]_0", "(R1).k1") to the CN of
// its value reference. Returns an empty string if nothing matches.
static std::string displayNameToCN(const std::string& displayName)
{
  if (pDataModel == nullptr || displayName.empty())
    return "";

  const CDataObject* obj = pDataModel->findObjectByDisplayName(displayName);

  if (obj != nullptr && obj->getObjectType() != "Reference")
    obj = obj->getValueObject();

  return obj != nullptr ? std::string(obj->getCN()) : "";
}

// Splits "name[a][b]" into every (base, indices) pair with whole index groups
// at the end, starting with no indices: ("name[a][b]", ""), ("name[a]",
// "[b]"), ("name", "[a][b]").
static std::vector<std::pair<std::string, std::string>> splitTrailingIndices(const std::string& text)
{
  std::vector<std::pair<std::string, std::string>> result;
  result.emplace_back(text, "");

  size_t pos = text.size();
  while (pos > 0 && text[pos - 1] == ']')
  {
    size_t open = text.rfind('[', pos - 1);
    if (open == std::string::npos || open == 0)
      break;
    pos = open;
    result.emplace_back(text.substr(0, pos), text.substr(pos));
  }

  return result;
}

// The array that a CN points into, with the element's indices ("[P][P]") and
// their number. The shortest base is tried first: CDataArray asserts when it
// is asked for an element with the wrong number of indices, so a CN with
// indices must only be looked up after checking that number.
static const CDataArray* findArrayOfElement(const std::string& cn, std::string& indices, size_t& count)
{
  if (pDataModel == nullptr)
    return nullptr;

  auto splits = splitTrailingIndices(cn);
  for (size_t i = splits.size() - 1; i >= 1; --i)
  {
    const auto* array = dynamic_cast<const CDataArray*>(pDataModel->getObject(CCommonName(splits[i].first)));
    if (array != nullptr)
    {
      indices = splits[i].second;
      count = i;
      return array;
    }
  }
  return nullptr;
}

static bool hasDimensionality(const CDataArray* array, size_t count)
{
  return array->dimensionality() == count || array->dimensionality() == 0;
}

// getObject for a CN in an expression, without asking an array for an element
// with the wrong number of indices. Null if there is no such object (yet).
static const CDataObject* getExpressionObject(const std::string& cn)
{
  if (pDataModel == nullptr)
    return nullptr;

  std::string indices;
  size_t count = 0;
  const auto* array = findArrayOfElement(cn, indices, count);
  if (array != nullptr && !hasDimensionality(array, count))
    return nullptr;

  return dynamic_cast<const CDataObject*>(pDataModel->getObject(CCommonName(cn)));
}

// A CN in an expression is valid if its object exists or if it is an element
// of an existing array: task results only exist after the task has run.
static bool isExpressionCNValid(const std::string& cn)
{
  std::string indices;
  size_t count = 0;
  const auto* array = findArrayOfElement(cn, indices, count);
  if (array != nullptr)
    return hasDimensionality(array, count);

  return getExpressionObject(cn) != nullptr;
}

// The display name of an array element that does not exist yet, built as
// COPASI builds it for one that does: the task (not its problem or method),
// the array name and the indices, e.g.
// "TaskList[Linear Noise Approximation].Covariance matrix[P][P]".
static std::string arrayElementDisplayName(const CDataArray* array, const std::string& indices)
{
  std::string part;
  const auto* task = array->getObjectAncestor("Task");
  const auto* parent = array->getObjectParent();
  if (task != nullptr)
    part = task->getObjectDisplayName() + ".";
  else if (parent != nullptr && parent->getObjectType() != "Model")
    part = parent->getObjectDisplayName() + ".";
  return part + array->getObjectName() + indices;
}

// Builds the CN of a task object from its display name, e.g.
// "TaskList[Linear Noise Approximation].Covariance matrix[P][P]" ->
// "CN=Root,Vector=TaskList[Linear Noise Approximation],Method=Linear Noise
// Approximation,Array=Covariance matrix[P][P]". findObjectByDisplayName does
// not find task objects, and the elements of a result array do not exist
// before the task has run, so the CN is built from the array (which exists)
// and the indices.
static std::string taskDisplayNameToCN(const std::string& name)
{
  static const std::string prefix = "TaskList[";
  if (pDataModel == nullptr || name.compare(0, prefix.size(), prefix) != 0)
    return "";

  size_t close = name.find("].", prefix.size());
  if (close == std::string::npos)
    return "";

  auto taskName = name.substr(prefix.size(), close - prefix.size());
  auto rest = name.substr(close + 2);
  auto* taskList = pDataModel->getTaskList();
  if (taskList == nullptr || rest.empty() || taskList->getIndex(taskName) == C_INVALID_INDEX)
    return "";

  CCopasiTask* task = &(*taskList)[taskName];
  const CDataObject* containers[] = { task, task->getProblem(), task->getMethod() };

  auto splits = splitTrailingIndices(rest);
  for (size_t i = 0; i < splits.size(); ++i)
  {
    const auto& [base, indices] = splits[i];
    for (const auto* container : containers)
    {
      if (container == nullptr)
        continue;

      for (const char* type : { "Array=", "Reference=", "Object=" })
      {
        // the base is escaped, so it names a child; it never asks an array
        // for an element
        std::string cn = std::string(container->getCN()) + "," + type + CCommonName::escape(base);
        const auto* obj = dynamic_cast<const CDataObject*>(pDataModel->getObject(CCommonName(cn)));
        if (obj == nullptr)
          continue;
        if (indices.empty())
          return obj->getCN();
        const auto* array = dynamic_cast<const CDataArray*>(obj);
        if (array != nullptr && hasDimensionality(array, i))
          return std::string(obj->getCN()) + indices;
      }
    }
  }

  return "";
}

// Resolves a display name used in an expression to a CN: model objects with
// findObjectByDisplayName (non-references stand for their value, e.g.
// "Values[k]" or "P"), then task objects. Returns "" if nothing matches.
static std::string expressionNameToCN(const std::string& name)
{
  auto cn = displayNameToCN(name);
  if (!cn.empty())
    return cn;
  return taskDisplayNameToCN(name);
}

static const std::regex& expressionCNRegex()
{
  static const std::regex cnRegex(R"(<(CN=([^\\>]|\\.)*)>)");
  return cnRegex;
}

// Converts an expression in display syntax ("{Values[k].InitialValue}*2"),
// CN syntax ("<CN=Root,...>*2") or both mixed to a CN infix, and checks that it
// parses and that every object in it exists (array elements: their array).
static bool displayExpressionToCNInfix(const std::string& expr, std::string& infix, std::string& error)
{
  infix.clear();
  size_t i = 0;
  while (i < expr.size())
  {
    // CN parts are kept as they are; a '{' or '}' inside one is not a name
    if (expr.compare(i, 4, "<CN=") == 0)
    {
      size_t j = i + 4;
      while (j < expr.size() && expr[j] != '>')
      {
        if (expr[j] == '\\' && j + 1 < expr.size())
          ++j;
        ++j;
      }
      if (j >= expr.size())
      {
        error = "Unterminated CN in expression: '" + expr.substr(i) + "'";
        return false;
      }
      infix.append(expr, i, j + 1 - i);
      i = j + 1;
      continue;
    }

    if (expr[i] == '{')
    {
      size_t j = expr.find('}', i + 1);
      if (j == std::string::npos)
      {
        error = "Unterminated '{' in expression: '" + expr.substr(i) + "'";
        return false;
      }
      auto name = expr.substr(i + 1, j - i - 1);
      auto cn = expressionNameToCN(name);
      if (cn.empty())
      {
        error = "Cannot resolve '" + name + "' in expression";
        return false;
      }
      infix += "<" + cn + ">";
      i = j + 1;
      continue;
    }

    infix += expr[i++];
  }

  if (infix.find_first_not_of(" \t\r\n") == std::string::npos)
  {
    infix.clear();
    return true;
  }

  CExpression parsed("Expression");
  if (!parsed.setInfix(infix))
  {
    error = "Cannot parse expression '" + expr + "'";
    return false;
  }

  std::sregex_iterator it(infix.begin(), infix.end(), expressionCNRegex());
  std::sregex_iterator end;
  for (; it != end; ++it)
  {
    auto cn = (*it)[1].str();
    if (!isExpressionCNValid(cn))
    {
      error = "Cannot resolve object '" + cn + "' in expression";
      return false;
    }
  }

  return true;
}

// The display name that expressionNameToCN turns back into this CN, or "" if
// there is none (the CN is then written as is).
static std::string cnToExactDisplayName(const std::string& cn)
{
  if (pDataModel == nullptr)
    return "";

  std::string displayName;
  std::string objectCN;
  std::string indices;
  size_t count = 0;
  const auto* array = findArrayOfElement(cn, indices, count);
  if (array != nullptr)
  {
    // an array element, which may not exist before the task has run
    if (!hasDimensionality(array, count))
      return "";
    const auto* element = getExpressionObject(cn);
    displayName = element != nullptr ? element->getObjectDisplayName() : arrayElementDisplayName(array, indices);
  }
  else
  {
    const auto* obj = getExpressionObject(cn);
    if (obj == nullptr)
      return "";
    displayName = obj->getObjectDisplayName();
    objectCN = obj->getCN();
  }

  if (displayName.empty() || displayName.find('}') != std::string::npos)
    return "";

  auto back = expressionNameToCN(displayName);
  if (back.empty() || (back != cn && back != objectCN))
    return "";

  return displayName;
}

// Writes a CN infix with exact display names, so that
// displayExpressionToCNInfix gives the same infix back.
static std::string cnInfixToExactDisplay(const std::string& infix)
{
  std::string result;
  std::sregex_iterator it(infix.begin(), infix.end(), expressionCNRegex());
  std::sregex_iterator end;
  size_t lastPos = 0;
  for (; it != end; ++it)
  {
    const auto& match = *it;
    result.append(infix, lastPos, static_cast<size_t>(match.position()) - lastPos);
    auto displayName = cnToExactDisplayName(match[1].str());
    if (displayName.empty())
      result += match.str();
    else
      result += "{" + displayName + "}";
    lastPos = static_cast<size_t>(match.position() + match.length());
  }
  result.append(infix, lastPos, std::string::npos);
  return result;
}

// Returns true if the bound is a reference to a model object rather than a
// number, "-inf", "inf" or a percentage.
static bool isObjectBound(const std::string& bound)
{
  return bound.rfind("CN=", 0) == 0;
}

// Sets the lower or upper bound of an item from settings[key]: a number, or a
// string ("-inf", "inf", "-10%" or an object CN). When settings[key] is absent,
// null or empty, settings[key + "_name"] (a display name) is resolved to a CN.
// Returns false if a given bound could not be applied.
static bool setBoundFromJson(COptItem* optItem, const ordered_json& settings, const std::string& key, bool lower)
{
  std::string bound;

  if (settings.contains(key))
  {
    const auto& value = settings[key];
    if (value.is_number())
    {
      // COptItem::setLowerBound(double) formats with 6 digits only; keep full precision
      std::ostringstream str;
      str.precision(std::numeric_limits<double>::max_digits10);
      str << value.get<double>();
      bound = str.str();
    }
    else if (value.is_string())
      bound = value.get<std::string>();
    else if (!value.is_null())
      return false;
  }

  const std::string nameKey = key + "_name";
  if (bound.empty() && settings.contains(nameKey) && settings[nameKey].is_string())
  {
    bound = displayNameToCN(settings[nameKey].get<std::string>());
    if (bound.empty())
    {
      CCopasiMessage(CCopasiMessage::WARNING, "Could not resolve %s '%s'.",
                     nameKey.c_str(), settings[nameKey].get<std::string>().c_str());
      return false;
    }
  }

  if (bound.empty())
    return true; // nothing to change

  if (lower)
    optItem->setLowerBound(CRegisteredCommonName(bound));
  else
    optItem->setUpperBound(CRegisteredCommonName(bound));

  return true;
}

// Adds the experiments named in settings[key] to a fit item. Names are looked
// up in the given set and stored as keys; values that name no experiment are
// passed through, so keys are accepted as well.
template <typename AddFn>
static void addExperimentsFromJson(const ordered_json& settings, const std::string& key,
                                   const CExperimentSet* experiments, AddFn add)
{
  if (!settings.contains(key) || !settings[key].is_array())
    return;

  for (const auto& entry : settings[key])
  {
    if (!entry.is_string())
      continue;

    std::string value = entry.get<std::string>();
    const CExperiment* experiment = experiments != nullptr ? experiments->getExperiment(value) : nullptr;
    add(experiment != nullptr ? experiment->CCopasiParameter::getKey() : value);
  }
}

bool setOptItemFromJson(CCopasiParameterGroup* pGroup, nlohmann::ordered_json& settings)
{
  if (pGroup == nullptr)
    return false;

  auto* optItem = dynamic_cast<COptItem*>(pGroup);
  auto* fitItem = dynamic_cast<CFitItem*>(pGroup);

  if (optItem == nullptr)
    return false;

  // start first: percentage bounds ("-10%", "+10%") are relative to it
  if (settings.contains("start") && settings["start"].is_number())
    optItem->setStartValue(settings["start"].get<double>());

  bool ok = setBoundFromJson(optItem, settings, "lower", true);
  ok = setBoundFromJson(optItem, settings, "upper", false) && ok;

  // "affected" / "affected_validation" hold experiment names (as returned by
  // getFitItems), but CFitItem stores experiment keys.
  if (fitItem != nullptr)
  {
    auto* problem = getFitProblem();

    addExperimentsFromJson(settings, "affected",
      problem != nullptr ? &problem->getExperimentSet() : nullptr,
      [fitItem](const std::string& key) { fitItem->addExperiment(key); });

    addExperimentsFromJson(settings, "affected_validation",
      problem != nullptr ? &problem->getCrossValidationSet() : nullptr,
      [fitItem](const std::string& key) { fitItem->addCrossValidation(key); });
  }

  return ok;
}

int initCps()
{
  CRootContainer::init(0, nullptr);
  if (CRootContainer::getRoot() == nullptr)
    return -1;
  pDataModel = CRootContainer::addDatamodel();
  pDataModel->newModel(nullptr, true);
  return 0;
}

// Building the update sequence for a changed initial value is most of the cost
// of setValue, but the sequence depends only on the compiled model. Keep one per
// set of changed objects until the model is recompiled or replaced.
namespace
{
struct InitialSequenceCache
{
  const CMathContainer* pContainer = nullptr;
  std::chrono::steady_clock::time_point compileTime;
  std::map<std::vector<const CDataObject*>, std::unique_ptr<CCore::CUpdateSequence>> sequences;
};

InitialSequenceCache sInitialSequences;

void clearInitialSequences()
{
  sInitialSequences.sequences.clear();
  sInitialSequences.pContainer = nullptr;
}

// Does what CModel::updateInitialValues does, with the sequence from the cache.
void updateInitialValuesCached(CModel* model, std::set<const CDataObject*>& changedObjects, bool refreshParameterSet)
{
  model->compileIfNecessary(nullptr);

  auto& container = model->getMathContainer();
  auto& cache = sInitialSequences;
  if (cache.pContainer != &container || cache.compileTime != container.getCompileTime())
  {
    cache.sequences.clear();
    cache.pContainer = &container;
    cache.compileTime = container.getCompileTime();
  }

  auto& pSequence = cache.sequences[std::vector<const CDataObject*>(changedObjects.begin(), changedObjects.end())];
  if (!pSequence)
  {
    pSequence = std::make_unique<CCore::CUpdateSequence>(&container);
    model->buildInitialRefreshSequence(*pSequence, changedObjects);
  }

  container.fetchInitialState();
  container.applyUpdateSequence(*pSequence);
  container.pushInitialState();

  if (refreshParameterSet)
    model->refreshActiveParameterSet();
}

void updateInitialValuesCached(CModel* model, const CDataObject* changedObject, bool refreshParameterSet = true)
{
  std::set<const CDataObject*> changedObjects = { changedObject };
  updateInitialValuesCached(model, changedObjects, refreshParameterSet);
}
}

// Messages of the last failed Lyapunov run; empty after a successful run and
// after loading a model (clearLists).
static std::string mLyapunovError;
// messages of the last failed sensitivities run; "no results" before a run
static std::string mSensitivitiesError = "no results";

void destroyAPI()
{
  clearLists();

  if (pDataModel != nullptr)
    CRootContainer::removeDatamodel(pDataModel);

  pDataModel = nullptr;
  CRootContainer::destroy();
}

void clearLists()
{
  clearInitialSequences();
  mLyapunovError.clear();
  mSensitivitiesError = "no results";
  mFloatingSpecies.clear();
  mFloatingSpeciesIdMap.clear();
  mFloatingSpeciesOrder.clear();
  mBoundarySpecies.clear();
  mBoundarySpeciesIdMap.clear();
  mBoundarySpeciesOrder.clear();
  mCompartments.clear();
  mCompartmentsIdMap.clear();
  mCompartmentOrder.clear();
  mReactions.clear();
  mReactionsIdMap.clear();
  mReactionOrder.clear();
  mLocalParameters.clear();
  mLocalParameterOrder.clear();
  mGlobalParameters.clear();
  mGlobalParametersIdMap.clear();
  mGlobalParameterOrder.clear();
  mSelectionList.clear();
  mHasCustomSelection = false;
  mSelectedValues.clear();

  if (mpDataHandler != nullptr)
  {
    delete mpDataHandler;
    mpDataHandler = nullptr;
  }

  invalidateSimulationMatrix();
}

std::string getVersion()
{
  const CVersion& current = CVersion::VERSION;
  return current.getVersion();
}

// Reads COPASI's messages after position start as text, oldest first,
// leaving out filter matches and noise. Reading pops them off COPASI's queue;
// with keep, the messages in the text are put back unchanged, so that callers
// can still read them with getMessages(). They go back as RAW messages: same
// text, but they no longer count as errors for the queue's highest severity.
static std::string readMessages(int start, const std::string& filter, bool keep)
{
  if (CCopasiMessage::size() <= start)
    return "";

  int numMessages = CCopasiMessage::size();
  std::vector<std::string> messsages;
  for (int i = numMessages; i > start; --i)
  {
    auto msg = CCopasiMessage::getLastMessage();
    if (msg.getNumber() == 6401) // no more messages available
      break;
    auto text = msg.getText();
    if (msg.getNumber() == 8305) // never a need to see no output defined
      continue;
    if (!filter.empty() && text.find(filter) != std::string::npos)
      continue;
    if (text.empty())
      continue;
    messsages.push_back(text);
  }

  std::stringstream str;
  for (auto it = messsages.rbegin(); it != messsages.rend(); ++it)
  {
    str << *it << std::endl;
    if (keep)
      CCopasiMessage(CCopasiMessage::RAW, "%s", it->c_str());
  }

  return str.str();
}

std::string getMessages(int start, const std::string& filter)
{
  return readMessages(start, filter, false);
}

// For error texts built inside this API: the messages stay readable through
// getMessages() afterwards.
static std::string keptMessages(int start = 0, const std::string& filter = "")
{
  return readMessages(start, filter, true);
}

// Puts message text read with getMessages back, e.g. after an internal model
// info refresh took messages that must stay readable.
static void putBackMessages(std::string text)
{
  while (!text.empty() && text.back() == '\n')
    text.pop_back();
  if (!text.empty())
    CCopasiMessage(CCopasiMessage::RAW, "%s", text.c_str());
}

ordered_json convertDataHandlerToJSON(const CDataHandler& dh, bool includeData)
{
  auto& data = dh.getDuringData();

  ordered_json j;
  j["status"] = "success";
  j["num_variables"] = mSelectionList.size();
  j["recorded_steps"] = data.size();
  j["titles"] = mSelectionList;

  if (!includeData)
    return j;

  std::vector<std::vector<double>> columns;
  columns.reserve(mSelectionList.size());
  for (size_t i = 0; i < mSelectionList.size(); ++i)
  {
    std::vector<double> column;
    column.reserve(data.size());
    for (size_t j = 0; j < data.size(); ++j)
    {
      if (i < data[j].size())
        column.push_back(data[j][i]);
      else
        column.push_back(std::numeric_limits<double>::quiet_NaN());
    }
    columns.push_back(column);
  }
  j["columns"] = columns;

  return j;
}

ordered_json convertTimeSeriesToJSON(const CTimeSeries& ts, bool includeData)
{
  ordered_json j;
  j["status"] = "success";
  j["num_variables"] = ts.getNumVariables();
  j["recorded_steps"] = ts.getRecordedSteps();
  std::vector<std::string> titles;
  titles.reserve(ts.getNumVariables());
  for (size_t i = 0; i < ts.getNumVariables(); ++i)
    titles.push_back(ts.getTitle(i));
  j["titles"] = titles;

  if (!includeData)
    return j;

  std::vector<std::vector<double>> data;
  data.reserve(ts.getNumVariables());
  for (size_t i = 0; i < ts.getNumVariables(); ++i)
  {
    std::vector<double> column;
    column.reserve(ts.getRecordedSteps());
    for (size_t step = 0; step < ts.getRecordedSteps(); ++step)
      column.push_back(ts.getConcentrationData(step, i));
    data.push_back(std::move(column));
  }
  j["columns"] = data;

  return j;
}

void fillStream(const CTimeSeries& ts, std::stringstream& str)
{
  str << "<table>";
  str << "<thead>";

  for (int i = 0; i < ts.getNumVariables(); ++i)
  {
    str << "<th>" << ts.getTitle(i) << "</th>";
  }

  str << "</thead>";

  for (int i = 0; i < ts.getRecordedSteps(); ++i)
  {
    str << "<tr>";
    for (int j = 0; j < ts.getNumVariables(); ++j)
    {
      str << "<td>" << ts.getConcentrationData(i, j) << "</td>";
    }
    str << "</tr>";
  }

  str << "</table>";
}

void cpsFree(char* ptr)
{
  free(ptr);
}

double getValue(const std::string& nameOrId)
{
  if (auto* el = findElement(mFloatingSpecies, &mFloatingSpeciesIdMap, nameOrId))
    return el->pValue ? *el->pValue : std::numeric_limits<double>::quiet_NaN();

  if (auto* el = findElement(mBoundarySpecies, &mBoundarySpeciesIdMap, nameOrId))
    return el->pValue ? *el->pValue : std::numeric_limits<double>::quiet_NaN();

  if (auto* el = findElement(mCompartments, &mCompartmentsIdMap, nameOrId))
    return el->pValue ? *el->pValue : std::numeric_limits<double>::quiet_NaN();

  if (auto* el = findElement(mReactions, &mReactionsIdMap, nameOrId))
    return el->pValue ? *el->pValue : std::numeric_limits<double>::quiet_NaN();

  if (auto* el = findElement(mLocalParameters, nullptr, nameOrId))
    return el->pValue ? *el->pValue : std::numeric_limits<double>::quiet_NaN();

  if (auto* el = findElement(mGlobalParameters, &mGlobalParametersIdMap, nameOrId))
    return el->pValue ? *el->pValue : std::numeric_limits<double>::quiet_NaN();

  auto* ccObj = resolveMcaObject(nameOrId);
  if (ccObj)
    return *reinterpret_cast<const double*>(ccObj->getValuePointer());

  if (pDataModel)
  {
    auto* obj = const_cast<CDataObject*>(pDataModel->findObjectByDisplayName(nameOrId));
    if (!obj)
    {
      obj = const_cast<CDataObject*>(dynamic_cast<const CDataObject*>(pDataModel->getObjectFromCN(CCommonName(nameOrId))));
    }

    if (obj)
    {
      if (obj->getObjectType() == "Reference")
      {
        return *reinterpret_cast<const double*>(obj->getValuePointer());
      }

      auto* pMetab = dynamic_cast<CMetab*>(obj);
      if (pMetab)
      {
        return pMetab->getConcentration();
      }

      auto* pEntity = dynamic_cast<CModelEntity*>(obj);
      if (pEntity)
      {
        return pEntity->getValue();
      }
    }
  }

  return std::numeric_limits<double>::quiet_NaN();
}

bool setModelElement(std::map<std::string, CModelElement>& map, std::map<std::string, std::string>& idMap, const std::string& name, double value, CModel* model)
{
  auto* el = findElement(map, &idMap, name);
  if (el == nullptr)
    return false;

  CMetab* pMetab = dynamic_cast<CMetab*>(el->pObj);
  if (pMetab)
  {
    // The update before the change was needed in the past: without it the new
    // value was not reliably applied. That could not be reproduced with the
    // current COPASI, but it is kept as a cheap safeguard (the sequence is cached).
    updateInitialValuesCached(model, pMetab->getInitialConcentrationReference(), false);

    pMetab->setConcentration(value);
    pMetab->setInitialConcentration(value);
    updateInitialValuesCached(model, pMetab->getInitialConcentrationReference(), false);

    return true;
  }

  CModelEntity* pEntity = dynamic_cast<CModelEntity*>(el->pObj);
  if (pEntity)
  {
    auto change = [&]
      {
        pEntity->setValue(value);
        pEntity->setInitialValue(value);
        std::set<const CDataObject*> changes = { pEntity->getInitialValueReference(), pEntity->getValueReference() };
        updateInitialValuesCached(model, changes, true);
      };
    if (auto* pCompartment = dynamic_cast<CCompartment*>(pEntity))
    {
      const double oldSize = pCompartment->getInitialValue();
      changeCompartmentSize(model, pCompartment, change);
      // reset() keeps the new size (a constant); with preserve
      // "concentration" its species return to their initial concentrations,
      // so convert their reset values (particle numbers) to the new size.
      // The resetAll() values stay: resetAll() restores the old size too.
      auto* set = getNamedParameterSet(model, kResetSnapshot);
      if (mPreserve == CCore::Framework::Concentration && set != nullptr && oldSize > 0)
        for (const auto& metab : pCompartment->getMetabolites())
          if (auto* p = const_cast<CModelParameter*>(set->getModelParameter(metab.getCN())))
            p->setValue(p->getValue(kSnapshotFramework) * value / oldSize, kSnapshotFramework, false);
    }
    else
      change();
    return true;
  }

  return false;
}

static bool setInitialConcentrationByDisplayName(const std::string& name, double value, CModel* model)
{
  if (name.size() < 2 || name.compare(name.size() - 2, 2, "_0") != 0 || pDataModel == nullptr)
    return false;

  auto* obj = const_cast<CDataObject*>(pDataModel->findObjectByDisplayName(name));
  auto* set = getNamedParameterSet(model, kResetSnapshot);
  if (obj == nullptr || set == nullptr)
    return false;

  auto* pGroup = const_cast<CModelParameterGroup*>(
    dynamic_cast<const CModelParameterGroup*>(set->getModelParameter("String=Initial Species Values")));
  if (pGroup == nullptr)
    return false;

  auto* pMetab = dynamic_cast<CMetab*>(obj->getObjectParent());
  if (pMetab == nullptr)
    return false;

  updateInitialValuesCached(model, obj, false);
  pMetab->setInitialConcentration(value);
  updateInitialValuesCached(model, obj, false);

  auto* pParam = dynamic_cast<CModelParameterSpecies*>(pGroup->getModelParameter(pMetab->getCN()));
  if (pParam)
  {
    pParam->setValue(value, CCore::Framework::Concentration, true);
    return true;
  }

  return false;
}

void setValue(const std::string& nameOrId, double value)
{
  if (!pDataModel)
    return;

  auto* model = pDataModel->getModel();
  if (!model)
    return;

  if (setModelElement(mFloatingSpecies, mFloatingSpeciesIdMap, nameOrId, value, model))
    return;

  if (setModelElement(mBoundarySpecies, mBoundarySpeciesIdMap, nameOrId, value, model))
    return;

  if (setModelElement(mCompartments, mCompartmentsIdMap, nameOrId, value, model))
    return;

  if (setModelElement(mGlobalParameters, mGlobalParametersIdMap, nameOrId, value, model))
    return;

  if (auto* el = findElement(mLocalParameters, nullptr, nameOrId))
  {
    auto* pParam = dynamic_cast<CCopasiParameter*>(el->pObj);
    auto* pReaction = el->pObj != nullptr
      ? dynamic_cast<CReaction*>(el->pObj->getObjectAncestor("Reaction"))
      : nullptr;
    if (pReaction != nullptr && pParam != nullptr)
    {
      pReaction->setParameterValue(pParam->getObjectName(), value);
      // a run starts from the math container's initial state and writes it
      // back to the model: copy the new value there too, or it is lost
      updateInitialValuesCached(model, pParam->getValueReference(), true);
      return;
    }
  }

  setInitialConcentrationByDisplayName(nameOrId, value, model);
}

void setValueByName(const std::string& key, double dValue)
{
  if (!pDataModel)
    return;

  auto* model = pDataModel->getModel();
  if (!model)
    return;

  auto* obj = const_cast<CDataObject*>(pDataModel->findObjectByDisplayName(key));
  if (obj == NULL)
  {
    obj = const_cast<CDataObject*>(
      dynamic_cast<const CDataObject*>(pDataModel->getObjectFromCN(CCommonName(key))));

    if (obj == NULL)
      return;
  }


  bool isReference = obj->getObjectType() == "Reference";
  CMetab* pMetab = isReference ? dynamic_cast<CMetab*>(obj->getObjectParent())
    : dynamic_cast<CMetab*>(obj);

  CModelEntity* pEntity = isReference ? dynamic_cast<CModelEntity*>(obj->getObjectParent())
    : dynamic_cast<CModelEntity*>(obj);
  CCopasiParameter* pParam = isReference ? dynamic_cast<CCopasiParameter*>(obj->getObjectParent())
    : dynamic_cast<CCopasiParameter*>(obj);

  if (pMetab && obj->getObjectType() != "Reference")
  {
    obj = pMetab->getInitialConcentrationReference();
  }
  else if (pEntity && obj->getObjectType() != "Reference")
  {
    obj = pEntity->getInitialValueReference();
  }

  updateInitialValuesCached(model, obj);
  if (pMetab)
  {
    pMetab->setInitialConcentration(dValue);
  }
  else if (pEntity)
  {
    pEntity->setInitialValue(dValue);
  }
  else if (pParam)
  {
    CReaction* pReaction = dynamic_cast<CReaction*>(obj->getObjectAncestor("Reaction"));
    if (pReaction)
      pReaction->setParameterValue(pParam->getObjectName(), dValue);
  }
  updateInitialValuesCached(model, obj);
}

CDataObject* resolveSpecificMcaObject(const std::string& item, const std::string& abbrev, const std::string& arrayName, bool surroundArg1, bool surroundArg2)
{
  CDataObject* ccObj = NULL;
  if (item.find(abbrev) == 0 && item.rfind(")") == item.size() - 1)
  {
    auto pos = item.find(",");
    if (pos == std::string::npos)
      return NULL;
    auto arg1 = item.substr(abbrev.length(), pos - abbrev.length());
    if (arg1.empty())
      return NULL;
    // if the reaction name is not surrounded by ( and ) pad them
    if (surroundArg1 && arg1[0] != '(' && arg1[arg1.size() - 1] != ')')
      arg1 = "(" + arg1 + ")";
    auto arg2 = item.substr(pos + 1, item.size() - pos - 2);
    if (arg2.empty())
      return NULL;
    if (surroundArg2 && arg2[0] != '(' && arg2[arg2.size() - 1] != ')')
      arg2 = "(" + arg2 + ")";

    if (pDataModel == nullptr || pDataModel->getTaskList() == nullptr)
      return nullptr;

    auto* taskList = pDataModel->getTaskList();
    if (taskList->getIndex("Metabolic Control Analysis") == C_INVALID_INDEX)
      return nullptr;

    auto* task = dynamic_cast<CMCATask*>(&(*taskList)["Metabolic Control Analysis"]);
    auto* method = task ? dynamic_cast<CMCAMethod*>(task->getMethod()) : nullptr;

    if (method == nullptr)
      return nullptr;

    std::string cn = method->getCN() + std::string(",Array=") + arrayName + std::string("[") + arg1 + std::string("][") + arg2 + std::string("]");

    ccObj = const_cast<CDataObject*>(dynamic_cast<const CDataObject*>(pDataModel->getObject(cn)));

    if (ccObj)
    {
      std::string cn2 = ccObj->getCN();
      if (cn2 != cn)
        return NULL;
    }
  }

  return ccObj;
}

CDataObject* resolveMcaObject(const std::string& item)
{
  CDataObject* ccObj = resolveSpecificMcaObject(item, "uEE(", "Unscaled elasticities", true, false);
  if (ccObj)
  {
    return ccObj;
  }

  ccObj = resolveSpecificMcaObject(item, "EE(", "Scaled elasticities", true, false);
  if (ccObj)
  {
    return ccObj;
  }

  ccObj = resolveSpecificMcaObject(item, "uCCC(", "Unscaled concentration control coefficients", false, true);
  if (ccObj)
  {
    return ccObj;
  }

  ccObj = resolveSpecificMcaObject(item, "CCC(", "Scaled concentration control coefficients", false, true);
  if (ccObj)
  {
    return ccObj;
  }

  ccObj = resolveSpecificMcaObject(item, "uFCC(", "Unscaled flux control coefficients", true, true);
  if (ccObj)
  {
    return ccObj;
  }

  ccObj = resolveSpecificMcaObject(item, "FCC(", "Scaled flux control coefficients", true, true);
  if (ccObj)
  {
    return ccObj;
  }

  return NULL;
}

static std::string cnToDisplayName(const std::string& cn)
{
  if (!pDataModel)
    return cn;

  auto* obj = const_cast<CDataObject*>(dynamic_cast<const CDataObject*>(pDataModel->getObject(CCommonName(cn))));
  if (obj == NULL)
    return cn;

  auto isValidName = [](const std::string& name) -> bool
    {
      return !name.empty() && name.find("[not found]") == std::string::npos;
    };

  if (obj->getObjectType() == "Reference")
  {
    auto* parent = obj->getObjectParent();
    if (parent != NULL && parent->getObjectType() != "Model")
    {
      auto parentDisplayName = parent->getObjectDisplayName();
      if (isValidName(parentDisplayName))
        return parentDisplayName;
    }

    auto objectName = obj->getObjectName();
    if (isValidName(objectName))
      return objectName;
  }

  auto displayName = obj->getObjectDisplayName();
  if (isValidName(displayName))
    return displayName;

  auto objectName = obj->getObjectName();
  if (isValidName(objectName))
    return objectName;

  return cn;
}

void setSelectionList(const std::vector<std::string>& selectionList)
{
  ensureModel();

  mHasCustomSelection = true;
  mSelectionList = selectionList;

  if (mpDataHandler != nullptr)
    delete mpDataHandler;
  mpDataHandler = new CDataHandler();
  mSelectedValues.clear();

  std::vector<std::string> toBeRemoved;

  auto addElement = [&](CModelElement* el) -> bool
    {
      if (el == nullptr || el->pValue == nullptr)
        return false;
      // resolve object to get the correct CN for the data handler
      auto* obj = dynamic_cast<const CDataObject*> (pDataModel->getObject(el->cn));
      if (obj == nullptr)
        return false;
      auto cn = el->cn;
      if (obj->getObjectType() != "Reference")
        cn = obj->getValueObject()->getCN();
      
      mSelectedValues.push_back(el->pValue);      
      mpDataHandler->addDuringName(cn);
      return true;
    };

  for (auto& item : mSelectionList)
  {
    if (item == "Time" || item == "time")
    {
      mSelectedValues.push_back(&pDataModel->getModel()->getValue());
      mpDataHandler->addDuringName(pDataModel->getModel()->getValueReference()->getCN());
      continue;
    }

    if (addElement(findElement(mFloatingSpecies, &mFloatingSpeciesIdMap, item)))
      continue;
    if (addElement(findElement(mBoundarySpecies, &mBoundarySpeciesIdMap, item)))
      continue;
    if (addElement(findElement(mCompartments, &mCompartmentsIdMap, item)))
      continue;
    if (addElement(findElement(mReactions, &mReactionsIdMap, item)))
      continue;
    if (addElement(findElement(mLocalParameters, nullptr, item)))
      continue;
    if (addElement(findElement(mGlobalParameters, &mGlobalParametersIdMap, item)))
      continue;

    // see if item is a CN, in which case resolve it directly
    if (item.find("CN=") == 0)
    {
      auto* obj = const_cast<CDataObject*>(dynamic_cast<const CDataObject*>(pDataModel->getObject(item)));
      std::string name = obj ? obj->getObjectName() : std::string();
      if (obj != nullptr && name.find("[not found]") == std::string::npos)
      {
        mSelectedValues.push_back(reinterpret_cast<const double*>(obj->getValuePointer()));
        mpDataHandler->addDuringName(obj->getCN());
        continue;
      }
    }

    // we still havent found it ... lets try
    // to resolve it using display names. If that fails, go on: the entry may
    // be an MCA name (below), or is removed from the selection at the end, so
    // that names, values and recorded columns stay aligned.
    auto* obj = const_cast<CDataObject*>(pDataModel->findObjectByDisplayName(item));
    if (obj != NULL)
    {
      bool isReference = obj->getObjectType() == "Reference";
      if (isReference)
      {
        mSelectedValues.push_back(reinterpret_cast<const double*>(obj->getValuePointer()));
        mpDataHandler->addDuringName(obj->getCN());
        continue;
      }
      CMetab* pMetab = dynamic_cast<CMetab*>(obj);
      if (pMetab)
      {
        mSelectedValues.push_back(&pMetab->getConcentration());
        mpDataHandler->addDuringName(pMetab->getConcentrationReference()->getCN());
        continue;
      }

      CModelEntity* pEntity = dynamic_cast<CModelEntity*>(obj);
      if (pEntity)
      {
        mSelectedValues.push_back(&pEntity->getValue());
        mpDataHandler->addDuringName(pEntity->getValueReference()->getCN());
        continue;
      }
    }

    // elasticieties or control coefficients could also be in here with the
    // special notation of:
    //
    //  - uEE(ReactionName, SpeciesName)
    //  - EE(ReactionName, SpeciesName)
    //  - uCCC(SpeciesName, ReactionName)
    //  - CCC(SpeciesName, ReactionName)
    //  - uFCC(ReactionName, ReactionName)
    //  - FCC(ReactionName, ReactionName)
    //

    // lets try to resolve the special cases
    auto* ccObj = resolveMcaObject(item);
    if (ccObj)
    {
      mSelectedValues.push_back(reinterpret_cast<const double*>(ccObj->getValuePointer()));
      mpDataHandler->addDuringName(ccObj->getCN());
      continue;
    }

    toBeRemoved.push_back(item);
  }

  // remove entries that could not be resolved
  for (auto& item : toBeRemoved)
  {
    auto it = std::find(mSelectionList.begin(), mSelectionList.end(), item);
    if (it != mSelectionList.end())
      mSelectionList.erase(it);
  }
}

std::string expressionToString(const CExpression* expr)
{
  if (!expr)
    return std::string();

  return expressionToString(expr->getInfix());
}

std::string expressionToString(const std::string& infix)
{
  // this is a string like <CN=Root,Model=Iron Mouse Pv4 - HPX,Vector=Values[c0],Reference=InitialValue>*3.84615e-05+(<CN=Root,Model=Iron Mouse Pv4 - HPX,Vector=Values[a3],Reference=InitialValue>*<CN=Root,Model=Iron Mouse Pv4 - HPX,Reference=Initial Time>^3-<CN=Root,Model=Iron Mouse Pv4 - HPX,Vector=Values[a2],Reference=InitialValue>*<CN=Root,Model=Iron Mouse Pv4 - HPX,Reference=Initial Time>^2+<CN=Root,Model=Iron Mouse Pv4 - HPX,Vector=Values[a1],Reference=InitialValue>*<CN=Root,Model=Iron Mouse Pv4 - HPX,Reference=Initial Time>-<CN=Root,Model=Iron Mouse Pv4 - HPX,Vector=Values[a0],Reference=InitialValue>)*3.84615e-05
  // in a next step, we want to replace the CN=Root,Model=Iron Mouse Pv4 - HPX,Vector=Values[c0],Reference=InitialValue with the actual variable name
  // so first we capture the cn, then we look up the object by CN, and then we replace the CN with the object name
  // using the regex pattern: <(CN=([^\\\\>]|\\\\.)*)>

  static const std::regex cnRegex(R"(<(CN=([^\\>]|\\.)*)>)");

  std::string result;
  std::sregex_iterator it(infix.begin(), infix.end(), cnRegex);
  std::sregex_iterator end;
  size_t lastPos = 0;

  for (; it != end; ++it)
  {
    const auto& match = *it;
    result.append(infix, lastPos, static_cast<size_t>(match.position()) - lastPos);
    result += std::string("{") + cnToDisplayName(match[1].str()) + std::string("}");
    lastPos = static_cast<size_t>(match.position() + match.length());
  }

  result.append(infix, lastPos, std::string::npos);

  if (!result.empty())
    return result;

  return infix;
}

ordered_json buildModelInfo()
{
  mFloatingSpecies.clear();
  mFloatingSpeciesIdMap.clear();
  mFloatingSpeciesOrder.clear();
  mBoundarySpecies.clear();
  mBoundarySpeciesIdMap.clear();
  mBoundarySpeciesOrder.clear();
  mCompartments.clear();
  mCompartmentsIdMap.clear();
  mCompartmentOrder.clear();
  mReactions.clear();
  mReactionsIdMap.clear();
  mReactionOrder.clear();
  mLocalParameters.clear();
  mLocalParameterOrder.clear();
  mGlobalParameters.clear();
  mGlobalParametersIdMap.clear();
  mGlobalParameterOrder.clear();
  mSelectionList.clear();
  mSelectionList.push_back("Time");
  mSelectedValues.clear();

  ordered_json modelInfo;
  if (pDataModel == nullptr || pDataModel->getModel() == nullptr)
  {
    modelInfo["status"] = "error";
    modelInfo["messages"] = "No model loaded";
    return modelInfo;
  }

  auto* pModel = pDataModel->getModel();
  auto& pMetabs = pModel->getMetabolites();
  auto& pReactions = pModel->getReactions();
  auto& pCompartments = pModel->getCompartments();
  auto& pModelValues = pModel->getModelValues();
  auto& pEvents = pModel->getEvents();

  std::vector<json> species;
  for (auto& metab : pMetabs)
  {
    ordered_json m;
    m["name"] = metab.getObjectName();
    m["id"] = metab.getSBMLId();
    m["compartment"] = metab.getCompartment() ? metab.getCompartment()->getObjectName() : "";
    m["initial_concentration"] = metab.getInitialConcentration();
    m["initial_particle_number"] = metab.getInitialValue();
    m["particle_number"] = metab.getValue();
    m["concentration"] = metab.getConcentration();
    m["type"] = CModelEntity::StatusName[metab.getStatus()];

    CModelElement s = {
        &metab,
        metab.getSBMLId(),
        metab.getInitialConcentrationReference()->getCN(),
        metab.getConcentrationReference()->getCN(),
        &metab.getConcentration(),
        reinterpret_cast<const double*>(metab.getConcentrationRateReference()->getValuePointer()) };

    if (metab.getStatus() == CModelEntity::Status::FIXED)
    {
      mBoundarySpecies[metab.getObjectName()] = s;
      mBoundarySpeciesIdMap[metab.getSBMLId()] = metab.getObjectName();
      mBoundarySpeciesOrder.push_back(metab.getObjectName());
    }
    else
    {
      mFloatingSpecies[metab.getObjectName()] = s;
      mFloatingSpeciesIdMap[metab.getSBMLId()] = metab.getObjectName();
      mFloatingSpeciesOrder.push_back(metab.getObjectName());
      mSelectionList.push_back(metab.getObjectName());
    }

    m["initial_expression"] = expressionToString(metab.getInitialExpressionPtr());
    m["expression"] = expressionToString(metab.getExpressionPtr());

    species.push_back(m);
  }
  modelInfo["species"] = species;

  std::vector<json> compartments;
  for (auto& compartment : pCompartments)
  {
    ordered_json c;
    c["name"] = compartment.getObjectName();
    c["id"] = compartment.getSBMLId();
    c["initial_size"] = compartment.getInitialValue();
    c["size"] = compartment.getValue();
    c["type"] = CModelEntity::StatusName[compartment.getStatus()];
    c["initial_expression"] = expressionToString(compartment.getInitialExpressionPtr());
    c["expression"] = expressionToString(compartment.getExpressionPtr());
    compartments.push_back(c);

    CModelElement cp = {
        &compartment,
        compartment.getSBMLId(),
        compartment.getInitialValueReference()->getCN(),
        compartment.getValueReference()->getCN(),
        &compartment.getValue() };
    mCompartments[compartment.getObjectName()] = cp;
    mCompartmentsIdMap[compartment.getSBMLId()] = compartment.getObjectName();
    mCompartmentOrder.push_back(compartment.getObjectName());

    if (compartment.getStatus() != CModelEntity::Status::FIXED)
      mSelectionList.push_back(compartment.getObjectName());
  }
  modelInfo["compartments"] = compartments;

  std::vector<json> reactions;
  for (auto& reaction : pReactions)
  {
    ordered_json r;
    r["name"] = reaction.getObjectName();
    r["id"] = reaction.getSBMLId();
    r["reversible"] = reaction.isReversible();
    r["scheme"] = reaction.getReactionScheme();
    r["flux"] = reaction.getFlux();
    r["particle_flux"] = reaction.getParticleFlux();

    std::vector<json> localParameters;
    auto& fun_params = reaction.getFunctionParameters();
    auto num_params = fun_params.size();
    for (size_t i = 0; i < num_params; ++i)
    {
      auto* fun_parameter = fun_params[i];
      auto& name = fun_parameter->getObjectName();
      if (reaction.isLocalParameter(name) == false)
        continue;
      ordered_json p;
      p["name"] = name;
      p["value"] = reaction.getParameterValue(name);
      localParameters.push_back(p);

      auto& cns = reaction.getParameterCNs(name);
      auto& obj = reaction.getParameterObjects(name);

      if (cns.empty() || obj.empty())
        continue;

      CModelElement lp = {
          const_cast<CDataObject*>(obj[0]),
          "",
          cns[0],
          cns[0],
          obj[0] ? reinterpret_cast<const double*>(obj[0]->getValuePointer()) : nullptr };
      auto displayName = obj[0]->getObjectDisplayName();
      mLocalParameters[displayName] = lp;
      mLocalParameterOrder.push_back(displayName);
    }
    r["local_parameters"] = localParameters;
    reactions.push_back(r);

    CModelElement re = {
        &reaction,
        reaction.getSBMLId(),
        reaction.getFluxReference()->getCN(),
        reaction.getFluxReference()->getCN(),
        &reaction.getFlux() };
    mReactions[reaction.getObjectName()] = re;
    mReactionsIdMap[reaction.getSBMLId()] = reaction.getObjectName();
    mReactionOrder.push_back(reaction.getObjectName());
  }
  modelInfo["reactions"] = reactions;

  // global parameters
  std::vector<json> globalParameters;
  for (auto& param : pModelValues)
  {
    ordered_json p;
    p["name"] = param.getObjectName();
    p["id"] = param.getSBMLId();
    p["value"] = param.getValue();
    p["initial_value"] = param.getInitialValue();
    p["type"] = CModelEntity::StatusName[param.getStatus()];
    p["initial_expression"] = expressionToString(param.getInitialExpressionPtr());
    p["expression"] = expressionToString(param.getExpressionPtr());
    globalParameters.push_back(p);

    CModelElement gp = {
        &param,
        param.getSBMLId(),
        param.getInitialValueReference()->getCN(),
        param.getValueReference()->getCN(),
        &param.getValue() };
    mGlobalParameters[param.getObjectName()] = gp;
    mGlobalParametersIdMap[param.getSBMLId()] = param.getObjectName();
    mGlobalParameterOrder.push_back(param.getObjectName());

    if (param.getStatus() != CModelEntity::Status::FIXED)
      mSelectionList.push_back(param.getObjectName());
  }
  modelInfo["global_parameters"] = globalParameters;

  modelInfo["events"] = ordered_json::array();
  for (auto& event : pEvents)
  {
    ordered_json e;
    e["name"] = event.getObjectName();
    e["id"] = event.getSBMLId();
    e["trigger"] = expressionToString(event.getTriggerExpressionPtr());
    e["delay"] = expressionToString(event.getDelayExpressionPtr());
    e["priority"] = expressionToString(event.getPriorityExpressionPtr());
    std::stringstream targets;
    for (auto& assignment : event.getAssignments())
    {
      if (!assignment.getTargetObject())
        continue;
      auto* assignmentObj = assignment.getTargetObject();
      auto assignmentObjName = cnToDisplayName(assignmentObj->getCN());
      targets << assignmentObjName << " = " << expressionToString(assignment.getExpressionPtr()) << "; ";
    }
    auto assignments = targets.str();
    if (!assignments.empty())
      assignments = assignments.substr(0, assignments.size() - 2);
    e["assignments"] = assignments;
    modelInfo["events"].push_back(e);
  }

  modelInfo["time"] = pModel->getValue();

  modelInfo["model"]["name"] = pModel->getObjectName();
  modelInfo["model"]["notes"] = pModel->getNotes();
  modelInfo["model"]["time_unit"] = pModel->getTimeUnit();
  modelInfo["model"]["volume_unit"] = pModel->getVolumeUnit();
  modelInfo["model"]["quantity_unit"] = pModel->getQuantityUnit();
  modelInfo["model"]["area_unit"] = pModel->getAreaUnit();
  modelInfo["model"]["length_unit"] = pModel->getLengthUnit();
  modelInfo["model"]["initial_time"] = pModel->getInitialTime();
  modelInfo["model"]["avogadro"] = pModel->getAvogadro();
  modelInfo["model"]["model_type"] = pModel->getModelType() == CModel::ModelType::deterministic ? "deterministic" : "stochastic";
  modelInfo["model"]["time"] = pModel->getTime();
 
  modelInfo["status"] = "success";
  // a status report: it delivers pending messages once and removes them
  modelInfo["messages"] = getMessages(0, "No Output");

  setSelectionList(mSelectionList);

  return modelInfo;
}

static ordered_json buildModelInfoKeepingSelection()
{
  auto savedSelection = mSelectionList;
  bool custom = mHasCustomSelection;
  auto info = buildModelInfo();
  mHasCustomSelection = custom;
  if (custom)
    setSelectionList(savedSelection);
  return info;
}

std::string getModelInfo()
{
  if (pDataModel == nullptr)
    initCps();

  return buildModelInfoKeepingSelection().dump(mIndent);
}

enum class ModelChangeOp
{
  Update,
  Create,
  Delete
};

struct ModelChangeLists
{
  std::vector<ordered_json> updates;
  std::vector<ordered_json> creates;
  std::vector<ordered_json> deletes;
};

static bool jsonContainsKey(const ordered_json& j, const std::string& key)
{
  if (!j.contains(key))
    return false;
  const auto& v = j.at(key);
  return !v.is_null() && !v.is_discarded();
}

static std::string jsonGetString(const ordered_json& j, const std::string& key)
{
  if (!jsonContainsKey(j, key) || !j.at(key).is_string())
    return {};
  return j.at(key).get<std::string>();
}

static bool jsonGetNumber(const ordered_json& j, const std::string& key, double& value)
{
  if (!jsonContainsKey(j, key) || !j.at(key).is_number())
    return false;
  value = j.at(key).get<double>();
  return true;
}

static std::string trimCopy(std::string s)
{
  auto notSpace = [](unsigned char c) { return !std::isspace(c); };
  s.erase(s.begin(), std::find_if(s.begin(), s.end(), notSpace));
  s.erase(std::find_if(s.rbegin(), s.rend(), notSpace).base(), s.end());
  return s;
}

static bool parseModelChangeOp(const ordered_json& item, ModelChangeOp& op, std::string& error)
{
  op = ModelChangeOp::Update;
  if (!jsonContainsKey(item, "op"))
    return true;
  if (!item.at("op").is_string())
  {
    error = "op must be a string";
    return false;
  }
  const auto s = item.at("op").get<std::string>();
  if (s.empty() || s == "update")
    op = ModelChangeOp::Update;
  else if (s == "create")
    op = ModelChangeOp::Create;
  else if (s == "delete")
    op = ModelChangeOp::Delete;
  else
  {
    error = "Unknown op '" + s + "'";
    return false;
  }
  return true;
}

static std::string collectModelChanges(const ordered_json& patch, const std::string& key, ModelChangeLists& out)
{
  if (!patch.contains(key))
    return {};
  if (!patch.at(key).is_array())
    return "'" + key + "' must be an array";

  for (const auto& item : patch.at(key))
  {
    if (!item.is_object())
      return "'" + key + "' items must be objects";
    ModelChangeOp op;
    std::string error;
    if (!parseModelChangeOp(item, op, error))
      return "'" + key + "': " + error;
    if (op == ModelChangeOp::Delete)
      out.deletes.push_back(item);
    else if (op == ModelChangeOp::Create)
      out.creates.push_back(item);
    else
      out.updates.push_back(item);
  }
  return {};
}

template <typename Vec>
static auto findBySbmlId(Vec& vec, const std::string& id)
{
  using Ptr = std::remove_reference_t<decltype(*vec.begin())>*;
  if (id.empty())
    return static_cast<Ptr>(nullptr);
  for (auto& el : vec)
  {
    if (el.getSBMLId() == id)
      return &el;
  }
  return static_cast<Ptr>(nullptr);
}

template <typename Vec>
static auto findByObjectName(Vec& vec, const std::string& name)
{
  using Ptr = std::remove_reference_t<decltype(*vec.begin())>*;
  if (name.empty())
    return static_cast<Ptr>(nullptr);
  for (auto& el : vec)
  {
    if (el.getObjectName() == name)
      return &el;
  }
  return static_cast<Ptr>(nullptr);
}

template <typename Vec>
static auto findModelObject(Vec& vec, const ordered_json& item) -> decltype(&vec[0])
{
  const auto id = jsonGetString(item, "id");
  if (!id.empty())
  {
    if (auto* byId = findBySbmlId(vec, id))
      return byId;
  }
  return findByObjectName(vec, jsonGetString(item, "name"));
}

template <typename Vec>
static auto findPatchedObject(Vec& vec, const ordered_json& item)
{
  if (auto* byNewName = findByObjectName(vec, jsonGetString(item, "new_name")))
    return byNewName;
  return findModelObject(vec, item);
}

template <typename Vec>
static bool objectExists(Vec& vec, const ordered_json& item)
{
  return findModelObject(vec, item) != nullptr;
}

static bool parseEntityStatus(const std::string& type, CModelEntity::Status& status, std::string& error)
{
  static const std::vector<std::string> names = { "fixed", "assignment", "reactions", "ode", "time" };
  if (std::find(names.begin(), names.end(), type) == names.end())
  {
    error = "Unknown type '" + type + "'";
    return false;
  }
  status = CModelEntity::StatusName.toEnum(std::string_view(type));
  return true;
}

static std::string displayExpressionToInfix(CDataModel* dm, const std::string& expr)
{
  if (dm == nullptr || expr.find('{') == std::string::npos)
    return expr;

  static const std::regex braceRegex(R"(\{([^}]*)\})");
  std::string result;
  std::sregex_iterator it(expr.begin(), expr.end(), braceRegex);
  std::sregex_iterator end;
  size_t lastPos = 0;
  for (; it != end; ++it)
  {
    const auto& match = *it;
    result.append(expr, lastPos, static_cast<size_t>(match.position()) - lastPos);
    auto name = match[1].str();
    auto* obj = const_cast<CDataObject*>(dm->findObjectByDisplayName(name));
    if (obj != nullptr)
      result += "<" + obj->getCN() + ">";
    else
      result.append(match.str());
    lastPos = static_cast<size_t>(match.position() + match.length());
  }
  result.append(expr, lastPos, std::string::npos);
  return result;
}

static CDataObject* resolveAssignmentTarget(CModel* pModel, const std::string& name)
{
  if (pModel == nullptr || name.empty())
    return nullptr;

  if (auto* metab = findByObjectName(pModel->getMetabolites(), name))
    return metab->getConcentrationReference();
  if (auto* param = findByObjectName(pModel->getModelValues(), name))
    return param->getValueReference();
  if (auto* compartment = findByObjectName(pModel->getCompartments(), name))
    return compartment->getValueReference();

  if (auto* metab = findBySbmlId(pModel->getMetabolites(), name))
    return metab->getConcentrationReference();
  if (auto* param = findBySbmlId(pModel->getModelValues(), name))
    return param->getValueReference();
  if (auto* compartment = findBySbmlId(pModel->getCompartments(), name))
    return compartment->getValueReference();

  if (pDataModel != nullptr)
  {
    auto* obj = const_cast<CDataObject*>(pDataModel->findObjectByDisplayName(name));
    if (obj != nullptr)
      return obj;
  }
  return nullptr;
}

static std::string requireIdentity(const ordered_json& item, const std::string& section)
{
  if (jsonGetString(item, "name").empty() && jsonGetString(item, "id").empty())
    return "'" + section + "' update/delete items require 'name' or 'id'";
  return {};
}

static std::string requireCreateName(const ordered_json& item, const std::string& section)
{
  if (jsonGetString(item, "name").empty())
    return "'" + section + "' create items require 'name'";
  return {};
}

static void renameInSelectionList(const std::string& oldName, const std::string& newName)
{
  if (oldName.empty() || newName.empty() || oldName == newName)
    return;

  const auto replaceAll = [](std::string& haystack, const std::string& from, const std::string& to)
    {
      size_t pos = 0;
      while ((pos = haystack.find(from, pos)) != std::string::npos)
      {
        haystack.replace(pos, from.size(), to);
        pos += to.size();
      }
    };

  for (auto& selected : mSelectionList)
  {
    if (selected == oldName)
    {
      selected = newName;
      continue;
    }
    replaceAll(selected, "[" + oldName + "]", "[" + newName + "]");
    replaceAll(selected, "(" + oldName + ").", "(" + newName + ").");
  }
}

template <typename Vec, typename T>
static std::string renameIfRequested(Vec& vec, T* obj, const ordered_json& item)
{
  const auto newName = jsonGetString(item, "new_name");
  if (newName.empty())
    return {};
  for (auto& el : vec)
  {
    if (&el != obj && el.getObjectName() == newName)
      return "Name already exists: " + newName;
  }
  const auto oldName = obj->getObjectName();
  if (!obj->setObjectName(newName))
    return "Failed to rename to '" + newName + "'";
  renameInSelectionList(oldName, newName);
  return {};
}

template <typename T>
static void applyNewId(T* obj, const ordered_json& item)
{
  if (jsonContainsKey(item, "new_id") && item.at("new_id").is_string())
    obj->setSBMLId(item.at("new_id").get<std::string>());
}

static std::string applyEntityCommon(CModelEntity* entity, const ordered_json& item)
{
  if (jsonContainsKey(item, "type"))
  {
    if (!item.at("type").is_string())
      return "'type' must be a string";
    CModelEntity::Status status;
    std::string error;
    if (!parseEntityStatus(item.at("type").get<std::string>(), status, error))
      return error;
    if (!entity->setStatus(status))
      return "Failed to set type";
    markSetByModelChange(entity);
  }
  if (jsonContainsKey(item, "initial_expression"))
  {
    if (!item.at("initial_expression").is_string())
      return "'initial_expression' must be a string";
    auto infix = displayExpressionToInfix(pDataModel, item.at("initial_expression").get<std::string>());
    if (entity->setInitialExpression(infix).isError())
      return "Failed to set initial_expression";
    markSetByModelChange(entity);
  }
  if (jsonContainsKey(item, "expression"))
  {
    if (!item.at("expression").is_string())
      return "'expression' must be a string";
    auto infix = displayExpressionToInfix(pDataModel, item.at("expression").get<std::string>());
    if (entity->setExpression(infix).isError())
      return "Failed to set expression";
  }
  return {};
}

static std::string applyModelAttributes(CModel* pModel, const ordered_json& model)
{
  if (jsonContainsKey(model, "name"))
  {
    if (!model.at("name").is_string())
      return "'model.name' must be a string";
    pModel->setObjectName(model.at("name").get<std::string>());
  }
  if (jsonContainsKey(model, "notes"))
  {
    if (!model.at("notes").is_string())
      return "'model.notes' must be a string";
    pModel->setNotes(model.at("notes").get<std::string>());
  }
  if (jsonContainsKey(model, "time_unit"))
  {
    if (!model.at("time_unit").is_string())
      return "'model.time_unit' must be a string";
    pModel->setTimeUnit(model.at("time_unit").get<std::string>());
  }
  if (jsonContainsKey(model, "volume_unit"))
  {
    if (!model.at("volume_unit").is_string())
      return "'model.volume_unit' must be a string";
    pModel->setVolumeUnit(model.at("volume_unit").get<std::string>());
  }
  if (jsonContainsKey(model, "area_unit"))
  {
    if (!model.at("area_unit").is_string())
      return "'model.area_unit' must be a string";
    pModel->setAreaUnit(model.at("area_unit").get<std::string>());
  }
  if (jsonContainsKey(model, "length_unit"))
  {
    if (!model.at("length_unit").is_string())
      return "'model.length_unit' must be a string";
    pModel->setLengthUnit(model.at("length_unit").get<std::string>());
  }
  if (jsonContainsKey(model, "quantity_unit"))
  {
    if (!model.at("quantity_unit").is_string())
      return "'model.quantity_unit' must be a string";
    pModel->setQuantityUnit(model.at("quantity_unit").get<std::string>(), mPreserve);
  }
  double number = 0;
  if (jsonGetNumber(model, "initial_time", number))
  {
    pModel->setInitialTime(number);
    markSetByModelChange(pModel);
  }
  if (jsonGetNumber(model, "avogadro", number))
    pModel->setAvogadro(number, mPreserve);
  if (jsonContainsKey(model, "model_type"))
  {
    if (!model.at("model_type").is_string())
      return "'model.model_type' must be a string";
    const auto type = model.at("model_type").get<std::string>();
    if (type != "deterministic" && type != "stochastic")
      return "Unknown model_type '" + type + "'";
    pModel->setModelType(CModel::ModelTypeNames.toEnum(std::string_view(type)));
  }
  return {};
}

static CCompartment* findCompartmentByNameOrId(CModel* pModel, const std::string& nameOrId)
{
  auto& vec = pModel->getCompartments();
  auto idx = vec.getIndex(nameOrId);
  if (idx != C_INVALID_INDEX)
    return &vec[idx];
  if (auto* c = findByObjectName(vec, nameOrId))
    return c;
  return findBySbmlId(vec, nameOrId);
}

// The initial size of a compartment in a model change: "initial_size", or
// "size" (older name, kept so existing code keeps working). Model info reports
// both, "initial_size" and the current "size".
static bool jsonGetCompartmentSize(const ordered_json& item, double& size)
{
  return jsonGetNumber(item, "initial_size", size) || jsonGetNumber(item, "size", size);
}

static std::string applyCompartmentAttributes(CModel* pModel, CCompartment* compartment, const ordered_json& item)
{
  auto error = renameIfRequested(pModel->getCompartments(), compartment, item);
  if (!error.empty())
    return error;
  applyNewId(compartment, item);
  double size = 0;
  if (jsonGetCompartmentSize(item, size))
  {
    changeCompartmentSize(pModel, compartment, [&]
      {
        auto* obj = compartment->getInitialValueReference();
        pModel->updateInitialValues(obj, false);
        compartment->setInitialValue(size);
        pModel->updateInitialValues(obj, false);
      });
    markSetByModelChange(compartment);
  }
  return applyEntityCommon(compartment, item);
}

static std::string applySpeciesAttributes(CModel* pModel, CMetab* metab, const ordered_json& item)
{
  auto error = renameIfRequested(pModel->getMetabolites(), metab, item);
  if (!error.empty())
    return error;
  applyNewId(metab, item);

  const auto compartment = jsonGetString(item, "compartment");
  if (!compartment.empty())
  {
    auto* found = findCompartmentByNameOrId(pModel, compartment);
    if (found == nullptr)
      return "Unknown compartment '" + compartment + "'";
    auto* current = metab->getCompartment();
    if (current != found && !metab->setCompartment(found->getObjectName()))
      return "Failed to move species to compartment '" + found->getObjectName() + "'";
  }

  error = applyEntityCommon(metab, item);
  if (!error.empty())
    return error;

  double number = 0;
  if (jsonGetNumber(item, "initial_particle_number", number))
  {
    auto* obj = metab->getInitialValueReference();
    pModel->updateInitialValues(obj, false);
    metab->setInitialValue(number);
    pModel->updateInitialValues(obj, false);
    markSetByModelChange(metab);
  }
  if (jsonGetNumber(item, "initial_concentration", number))
  {
    auto* obj = metab->getInitialConcentrationReference();
    pModel->updateInitialValues(obj, false);
    metab->setInitialConcentration(number);
    pModel->updateInitialValues(obj, false);
    markSetByModelChange(metab);
  }
  return {};
}

static std::string applyParameterAttributes(CModel* pModel, CModelValue* param, const ordered_json& item)
{
  auto error = renameIfRequested(pModel->getModelValues(), param, item);
  if (!error.empty())
    return error;
  applyNewId(param, item);
  error = applyEntityCommon(param, item);
  if (!error.empty())
    return error;
  double number = 0;
  if (jsonGetNumber(item, "initial_value", number))
  {
    auto* obj = param->getInitialValueReference();
    pModel->updateInitialValues(obj, false);
    param->setInitialValue(number);
    pModel->updateInitialValues(obj, false);
    markSetByModelChange(param);
  }
  if (jsonGetNumber(item, "value", number))
  {
    param->setValue(number);
    markSetByModelChange(param);
  }
  return {};
}

static std::string applyLocalParameters(CReaction* reaction, const ordered_json& item)
{
  if (!jsonContainsKey(item, "local_parameters"))
    return {};
  if (!item.at("local_parameters").is_array())
    return "'local_parameters' must be an array";

  for (const auto& lp : item.at("local_parameters"))
  {
    if (!lp.is_object())
      return "local parameter items must be objects";
    const auto name = jsonGetString(lp, "name");
    if (name.empty())
      return "local parameter items require 'name'";
    double value = 0;
    if (!jsonGetNumber(lp, "value", value))
      return "local parameter '" + name + "' requires numeric 'value'";
    if (!reaction->isLocalParameter(name))
      return "Not a local parameter: " + name;
    reaction->setParameterValue(name, value);
    markSetByModelChange(reaction->getParameters().getParameter(name));
  }
  return {};
}

static void addToSelectionList(const std::string& name);

template <typename Vec>
static std::set<std::string> collectObjectNames(Vec& vec)
{
  std::set<std::string> names;
  for (auto& el : vec)
    names.insert(el.getObjectName());
  return names;
}

static void addNewlyCreatedModelElementsToSelectionList(CModel* pModel,
  const std::set<std::string>& oldSpecies,
  const std::set<std::string>& oldCompartments)
{
  if (pModel == nullptr)
    return;
  for (auto& metab : pModel->getMetabolites())
  {
    if (oldSpecies.count(metab.getObjectName()) == 0 && metab.getStatus() != CModelEntity::Status::FIXED)
      addToSelectionList(metab.getObjectName());
  }
  for (auto& compartment : pModel->getCompartments())
  {
    if (oldCompartments.count(compartment.getObjectName()) == 0 && compartment.getStatus() != CModelEntity::Status::FIXED)
      addToSelectionList(compartment.getObjectName());
  }
}

static std::string applyReactionScheme(CModel* pModel, CReaction* reaction, const ordered_json& item)
{
  const bool hasScheme = jsonContainsKey(item, "scheme");
  const bool hasReversible = jsonContainsKey(item, "reversible");
  if (!hasScheme && !hasReversible)
    return {};

  if (hasScheme && !item.at("scheme").is_string())
    return "'scheme' must be a string";
  if (hasReversible && !item.at("reversible").is_boolean())
    return "'reversible' must be a boolean";

  auto oldSpecies = collectObjectNames(pModel->getMetabolites());
  auto oldCompartments = collectObjectNames(pModel->getCompartments());

  CReactionInterface ri;
  ri.init(*reaction);
  if (hasScheme)
    ri.setChemEqString(item.at("scheme").get<std::string>(), "");
  if (hasReversible)
    ri.setReversibility(item.at("reversible").get<bool>(), "");
  ri.createMetabolites();
  ri.createOtherObjects();
  if (!ri.writeBackToReaction(reaction, false))
    return "Failed to apply reaction scheme";

  addNewlyCreatedModelElementsToSelectionList(pModel, oldSpecies, oldCompartments);
  return {};
}

static std::string applyReactionAttributes(CModel* pModel, CReaction* reaction, const ordered_json& item)
{
  auto error = renameIfRequested(pModel->getReactions(), reaction, item);
  if (!error.empty())
    return error;
  applyNewId(reaction, item);
  error = applyReactionScheme(pModel, reaction, item);
  if (!error.empty())
    return error;
  return applyLocalParameters(reaction, item);
}

static std::string parseEventAssignments(const ordered_json& assignments, std::vector<std::pair<std::string, std::string>>& out)
{
  if (assignments.is_string())
  {
    std::stringstream ss(assignments.get<std::string>());
    std::string part;
    while (std::getline(ss, part, ';'))
    {
      auto trimmed = trimCopy(part);
      if (trimmed.empty())
        continue;
      auto eq = trimmed.find('=');
      if (eq == std::string::npos)
        return "Event assignment string must contain '='";
      auto target = trimCopy(trimmed.substr(0, eq));
      auto expression = trimCopy(trimmed.substr(eq + 1));
      if (target.empty())
        return "Event assignment is missing a target";
      out.emplace_back(target, expression);
    }
    return {};
  }

  if (!assignments.is_array())
    return "'assignments' must be an array or string";

  for (const auto& a : assignments)
  {
    if (!a.is_object())
      return "event assignments must be objects";
    const auto target = jsonGetString(a, "target");
    if (target.empty())
      return "event assignments require 'target'";
    if (!jsonContainsKey(a, "expression") || !a.at("expression").is_string())
      return "event assignments require string 'expression'";
    out.emplace_back(target, a.at("expression").get<std::string>());
  }
  return {};
}

static std::string applyEventAssignments(CModel* pModel, CEvent* event, const ordered_json& item)
{
  if (!jsonContainsKey(item, "assignments"))
    return {};

  std::vector<std::pair<std::string, std::string>> assignments;
  auto error = parseEventAssignments(item.at("assignments"), assignments);
  if (!error.empty())
    return error;

  std::vector<std::string> keys;
  for (auto& assignment : event->getAssignments())
    keys.push_back(assignment.getKey());
  for (const auto& key : keys)
    event->deleteAssignment(key);

  for (const auto& [target, expression] : assignments)
  {
    auto* targetObj = resolveAssignmentTarget(pModel, target);
    if (targetObj == nullptr)
      return "Unknown event assignment target '" + target + "'";
    auto* assignment = new CEventAssignment(targetObj->getCN(), event);
    if (!event->getAssignments().add(assignment, true))
    {
      delete assignment;
      return "Failed to add event assignment for '" + target + "'";
    }
    auto infix = displayExpressionToInfix(pDataModel, expression);
    if (!assignment->setExpression(infix))
      return "Failed to set event assignment expression for '" + target + "'";
  }
  return {};
}

static std::string applyEventAttributes(CModel* pModel, CEvent* event, const ordered_json& item)
{
  auto error = renameIfRequested(pModel->getEvents(), event, item);
  if (!error.empty())
    return error;
  applyNewId(event, item);

  if (jsonContainsKey(item, "trigger"))
  {
    if (!item.at("trigger").is_string())
      return "'trigger' must be a string";
    auto infix = displayExpressionToInfix(pDataModel, item.at("trigger").get<std::string>());
    if (!event->setTriggerExpression(infix))
      return "Failed to set event trigger";
  }
  if (jsonContainsKey(item, "delay"))
  {
    if (!item.at("delay").is_string())
      return "'delay' must be a string";
    auto infix = displayExpressionToInfix(pDataModel, item.at("delay").get<std::string>());
    if (!event->setDelayExpression(infix))
      return "Failed to set event delay";
  }
  if (jsonContainsKey(item, "priority"))
  {
    if (!item.at("priority").is_string())
      return "'priority' must be a string";
    auto infix = displayExpressionToInfix(pDataModel, item.at("priority").get<std::string>());
    if (!event->setPriorityExpression(infix))
      return "Failed to set event priority";
  }
  return applyEventAssignments(pModel, event, item);
}

static void removeFromSelectionList(const std::string& name)
{
  if (name.empty())
    return;
  mSelectionList.erase(std::remove(mSelectionList.begin(), mSelectionList.end(), name), mSelectionList.end());
}

template <typename T>
static void removeObjectFromSelectionList(T* obj)
{
  if (obj == nullptr)
    return;
  removeFromSelectionList(obj->getObjectName());
  removeFromSelectionList(obj->getSBMLId());
}

static void addToSelectionList(const std::string& name)
{
  if (name.empty())
    return;
  if (std::find(mSelectionList.begin(), mSelectionList.end(), name) == mSelectionList.end())
    mSelectionList.push_back(name);
}

static std::string validateCreateNames(const ModelChangeLists& lists, const std::string& section)
{
  std::set<std::string> names;
  for (const auto& item : lists.creates)
  {
    auto name = jsonGetString(item, "name");
    if (name.empty())
      continue;
    if (!names.insert(name).second)
      return "'" + section + "' create lists a duplicate name '" + name + "'";
  }
  return {};
}

template <typename Vec>
static std::string validateExisting(Vec& vec, const std::vector<ordered_json>& items, const std::string& section)
{
  for (const auto& item : items)
  {
    auto error = requireIdentity(item, section);
    if (!error.empty())
      return error;
    if (!objectExists(vec, item))
      return "Unknown " + section + " '" + (jsonGetString(item, "id").empty() ? jsonGetString(item, "name") : jsonGetString(item, "id")) + "'";
  }
  return {};
}

template <typename Vec>
static std::string validateCreates(Vec& vec, const ModelChangeLists& lists, const std::string& section)
{
  auto error = validateCreateNames(lists, section);
  if (!error.empty())
    return error;
  for (const auto& item : lists.creates)
  {
    error = requireCreateName(item, section);
    if (!error.empty())
      return error;
    const auto name = jsonGetString(item, "name");
    bool deleting = false;
    for (const auto& del : lists.deletes)
    {
      auto* existing = findModelObject(vec, del);
      if (existing != nullptr && existing->getObjectName() == name)
      {
        deleting = true;
        break;
      }
    }
    if (findByObjectName(vec, name) != nullptr && !deleting)
      return "'" + section + "' '" + name + "' already exists";
  }
  return {};
}

static std::string validateSpeciesCreates(CModel* pModel, const ModelChangeLists& species, const ModelChangeLists& compartments)
{
  auto error = validateCreates(pModel->getMetabolites(), species, "species");
  if (!error.empty())
    return error;

  std::set<std::string> createdCompartments;
  for (const auto& item : compartments.creates)
  {
    auto name = jsonGetString(item, "name");
    if (!name.empty())
      createdCompartments.insert(name);
  }

  for (const auto& item : species.creates)
  {
    const auto compartment = jsonGetString(item, "compartment");
    if (compartment.empty())
      return "'species' create items require 'compartment'";
    if (findCompartmentByNameOrId(pModel, compartment) == nullptr && createdCompartments.count(compartment) == 0)
      return "Unknown compartment '" + compartment + "'";
  }
  return {};
}

static std::string validateReactionCreates(const ModelChangeLists& reactions)
{
  auto error = validateCreateNames(reactions, "reactions");
  if (!error.empty())
    return error;
  for (const auto& item : reactions.creates)
  {
    error = requireCreateName(item, "reactions");
    if (!error.empty())
      return error;
    if (jsonGetString(item, "scheme").empty())
      return "'reactions' create items require 'scheme'";
  }
  return {};
}

std::string applyModelChanges(const std::string& json)
{
  // a change can alter dependencies without COPASI asking for a recompile
  // (e.g. a function body), so never reuse an update sequence across it
  clearInitialSequences();

  ordered_json patch;
  try
  {
    patch = ordered_json::parse(json, nullptr, true, true);
  }
  catch (const std::exception& e)
  {
    return jsonError(std::string("Invalid JSON: ") + e.what());
  }

  if (!patch.is_object())
    return jsonError("Model changes must be a JSON object");

  if (pDataModel == nullptr)
    initCps();
  ensureModel();
  if (pDataModel == nullptr || pDataModel->getModel() == nullptr)
    return jsonError("No model loaded");

  auto* pModel = pDataModel->getModel();

  // taken before the first change; the reset snapshots are rebased from it
  // after the patch, also when it fails after changing the model
  std::optional<ResetReference> resetReference;

  auto fail = [&](const std::string& messages) -> std::string
  {
    try
    {
      if (resetReference)
        rebaseResetSnapshots(pModel, *resetReference);
    }
    catch (...)
    {
    }
    try
    {
      // the refresh reports pending messages and removes them; they belong
      // to this failure and stay readable through getMessages()
      auto info = buildModelInfoKeepingSelection();
      if (info.contains("messages") && info["messages"].is_string())
        putBackMessages(info["messages"].get<std::string>());
    }
    catch (...)
    {
    }
    return jsonError(messages);
  };

  try
  {
    if (patch.contains("model") && !patch.at("model").is_object())
      return fail("'model' must be an object");

    ModelChangeLists compartments;
    ModelChangeLists parameters;
    ModelChangeLists species;
    ModelChangeLists reactions;
    ModelChangeLists events;

    auto error = collectModelChanges(patch, "compartments", compartments);
    if (error.empty())
      error = collectModelChanges(patch, "global_parameters", parameters);
    if (error.empty())
      error = collectModelChanges(patch, "species", species);
    if (error.empty())
      error = collectModelChanges(patch, "reactions", reactions);
    if (error.empty())
      error = collectModelChanges(patch, "events", events);
    if (!error.empty())
      return fail(error);

    error = validateExisting(pModel->getEvents(), events.deletes, "events");
    if (error.empty())
      error = validateExisting(pModel->getEvents(), events.updates, "events");
    if (error.empty())
      error = validateExisting(pModel->getReactions(), reactions.deletes, "reactions");
    if (error.empty())
      error = validateExisting(pModel->getReactions(), reactions.updates, "reactions");
    if (error.empty())
      error = validateExisting(pModel->getMetabolites(), species.deletes, "species");
    if (error.empty())
      error = validateExisting(pModel->getMetabolites(), species.updates, "species");
    if (error.empty())
      error = validateExisting(pModel->getModelValues(), parameters.deletes, "global_parameters");
    if (error.empty())
      error = validateExisting(pModel->getModelValues(), parameters.updates, "global_parameters");
    if (error.empty())
      error = validateExisting(pModel->getCompartments(), compartments.deletes, "compartments");
    if (error.empty())
      error = validateExisting(pModel->getCompartments(), compartments.updates, "compartments");
    if (error.empty())
      error = validateCreates(pModel->getCompartments(), compartments, "compartments");
    if (error.empty())
      error = validateCreates(pModel->getModelValues(), parameters, "global_parameters");
    if (error.empty())
      error = validateSpeciesCreates(pModel, species, compartments);
    if (error.empty())
      error = validateCreates(pModel->getReactions(), reactions, "reactions");
    if (error.empty())
      error = validateReactionCreates(reactions);
    if (error.empty())
      error = validateCreates(pModel->getEvents(), events, "events");
    if (!error.empty())
      return fail(error);

    resetReference = captureResetReference(pModel);
    RecordModelChange recording(*resetReference);

    if (patch.contains("model"))
    {
      error = applyModelAttributes(pModel, patch.at("model"));
      if (!error.empty())
        return fail(error);
    }

    for (const auto& item : events.deletes)
    {
      auto* event = findModelObject(pModel->getEvents(), item);
      removeObjectFromSelectionList(event);
      if (event == nullptr || !pModel->removeEvent(event, true))
        return fail("Failed to delete event");
    }
    for (const auto& item : reactions.deletes)
    {
      auto* reaction = findModelObject(pModel->getReactions(), item);
      removeObjectFromSelectionList(reaction);
      if (reaction != nullptr)
      {
        auto& fun_params = reaction->getFunctionParameters();
        for (size_t i = 0; i < fun_params.size(); ++i)
        {
          auto* fun_parameter = fun_params[i];
          if (fun_parameter == nullptr || reaction->isLocalParameter(fun_parameter->getObjectName()) == false)
            continue;
          auto& obj = reaction->getParameterObjects(fun_parameter->getObjectName());
          if (!obj.empty() && obj[0] != nullptr)
            removeFromSelectionList(obj[0]->getObjectDisplayName());
        }
      }
      if (reaction == nullptr || !pModel->removeReaction(reaction, true))
        return fail("Failed to delete reaction");
    }
    for (const auto& item : species.deletes)
    {
      auto* metab = findModelObject(pModel->getMetabolites(), item);
      removeObjectFromSelectionList(metab);
      if (metab == nullptr || !pModel->removeMetabolite(metab, true))
        return fail("Failed to delete species");
    }
    for (const auto& item : parameters.deletes)
    {
      auto* param = findModelObject(pModel->getModelValues(), item);
      removeObjectFromSelectionList(param);
      if (param == nullptr || !pModel->removeModelValue(param, true))
        return fail("Failed to delete global parameter");
    }
    for (const auto& item : compartments.deletes)
    {
      auto* compartment = findModelObject(pModel->getCompartments(), item);
      removeObjectFromSelectionList(compartment);
      if (compartment != nullptr)
      {
        for (auto& metab : pModel->getMetabolites())
        {
          if (metab.getCompartment() == compartment)
            removeObjectFromSelectionList(&metab);
        }
      }
      if (compartment == nullptr || !pModel->removeCompartment(compartment, true))
        return fail("Failed to delete compartment");
    }

    for (const auto& item : compartments.creates)
    {
      double size = 1.0;
      jsonGetCompartmentSize(item, size);
      auto* compartment = pModel->createCompartment(jsonGetString(item, "name"), size);
      if (compartment == nullptr)
        return fail("Failed to create compartment '" + jsonGetString(item, "name") + "'");
      resetReference->created.insert(compartment);
      error = applyCompartmentAttributes(pModel, compartment, item);
      if (!error.empty())
        return fail(error);
    }
    for (const auto& item : parameters.creates)
    {
      double value = 0.0;
      if (!jsonGetNumber(item, "initial_value", value))
        jsonGetNumber(item, "value", value);
      auto* param = pModel->createModelValue(jsonGetString(item, "name"), value);
      if (param == nullptr)
        return fail("Failed to create global parameter '" + jsonGetString(item, "name") + "'");
      resetReference->created.insert(param);
      error = applyParameterAttributes(pModel, param, item);
      if (!error.empty())
        return fail(error);
    }
    for (const auto& item : species.creates)
    {
      double concentration = 1.0;
      jsonGetNumber(item, "initial_concentration", concentration);
      auto status = CModelEntity::Status::REACTIONS;
      if (jsonContainsKey(item, "type") && item.at("type").is_string())
      {
        std::string statusError;
        if (!parseEntityStatus(item.at("type").get<std::string>(), status, statusError))
          return fail(statusError);
      }
      auto compartment = jsonGetString(item, "compartment");
      if (auto* found = findCompartmentByNameOrId(pModel, compartment))
        compartment = found->getObjectName();
      auto* metab = pModel->createMetabolite(jsonGetString(item, "name"), compartment, concentration, status);
      if (metab == nullptr)
        return fail("Failed to create species '" + jsonGetString(item, "name") + "'");
      resetReference->created.insert(metab);
      error = applySpeciesAttributes(pModel, metab, item);
      if (!error.empty())
        return fail(error);
    }
    for (const auto& item : reactions.creates)
    {
      auto* reaction = pModel->createReaction(jsonGetString(item, "name"));
      if (reaction == nullptr)
        return fail("Failed to create reaction '" + jsonGetString(item, "name") + "'");
      resetReference->created.insert(reaction);
      error = applyReactionAttributes(pModel, reaction, item);
      if (!error.empty())
        return fail(error);
    }
    for (const auto& item : events.creates)
    {
      auto* event = pModel->createEvent(jsonGetString(item, "name"));
      if (event == nullptr)
        return fail("Failed to create event '" + jsonGetString(item, "name") + "'");
      error = applyEventAttributes(pModel, event, item);
      if (!error.empty())
        return fail(error);
    }

    for (const auto& item : compartments.updates)
    {
      auto* compartment = findModelObject(pModel->getCompartments(), item);
      error = applyCompartmentAttributes(pModel, compartment, item);
      if (!error.empty())
        return fail(error);
    }
    for (const auto& item : parameters.updates)
    {
      auto* param = findModelObject(pModel->getModelValues(), item);
      error = applyParameterAttributes(pModel, param, item);
      if (!error.empty())
        return fail(error);
    }
    for (const auto& item : species.updates)
    {
      auto* metab = findModelObject(pModel->getMetabolites(), item);
      error = applySpeciesAttributes(pModel, metab, item);
      if (!error.empty())
        return fail(error);
    }
    for (const auto& item : reactions.updates)
    {
      auto* reaction = findModelObject(pModel->getReactions(), item);
      error = applyReactionAttributes(pModel, reaction, item);
      if (!error.empty())
        return fail(error);
    }
    for (const auto& item : events.updates)
    {
      auto* event = findModelObject(pModel->getEvents(), item);
      error = applyEventAttributes(pModel, event, item);
      if (!error.empty())
        return fail(error);
    }

    if (!pModel->forceCompile(nullptr))
      return fail(std::string("Failed to compile model: ") + keptMessages());

    // Numeric initials must be applied after compile; compile refreshes the
    // math container and can otherwise restore previous initial values.
    for (const auto& item : compartments.creates)
    {
      auto* compartment = findPatchedObject(pModel->getCompartments(), item);
      if (compartment != nullptr)
        applyCompartmentAttributes(pModel, compartment, item);
    }
    for (const auto& item : compartments.updates)
    {
      auto* compartment = findPatchedObject(pModel->getCompartments(), item);
      if (compartment != nullptr)
        applyCompartmentAttributes(pModel, compartment, item);
    }
    for (const auto& item : parameters.creates)
    {
      auto* param = findPatchedObject(pModel->getModelValues(), item);
      if (param != nullptr)
        applyParameterAttributes(pModel, param, item);
    }
    for (const auto& item : parameters.updates)
    {
      auto* param = findPatchedObject(pModel->getModelValues(), item);
      if (param != nullptr)
        applyParameterAttributes(pModel, param, item);
    }
    for (const auto& item : species.creates)
    {
      auto* metab = findPatchedObject(pModel->getMetabolites(), item);
      if (metab != nullptr)
        applySpeciesAttributes(pModel, metab, item);
    }
    for (const auto& item : species.updates)
    {
      auto* metab = findPatchedObject(pModel->getMetabolites(), item);
      if (metab != nullptr)
        applySpeciesAttributes(pModel, metab, item);
    }
    for (const auto& item : reactions.creates)
    {
      auto* reaction = findPatchedObject(pModel->getReactions(), item);
      if (reaction != nullptr)
        applyLocalParameters(reaction, item);
    }
    for (const auto& item : reactions.updates)
    {
      auto* reaction = findPatchedObject(pModel->getReactions(), item);
      if (reaction != nullptr)
        applyLocalParameters(reaction, item);
    }

    pModel->applyInitialValues();

    for (const auto& item : species.creates)
    {
      auto* metab = findPatchedObject(pModel->getMetabolites(), item);
      if (metab == nullptr)
        continue;
      if (metab->getStatus() != CModelEntity::Status::FIXED)
        addToSelectionList(metab->getObjectName());
      else
        removeFromSelectionList(metab->getObjectName());
    }

    rebaseResetSnapshots(pModel, *resetReference);
  }
  catch (CCopasiException&)
  {
    return fail(keptMessages());
  }
  catch (const std::exception& e)
  {
    return fail(e.what());
  }

  return getModelInfo();
}

void _removeFixedElementsFromSet(CModelParameterGroup* group)
{
  if (!group)
    return;

  std::vector<CModelParameter*> toBeRemoved;
  for (auto it = group->begin(); it != group->end(); ++it)
  {
    auto* p = *it;
    if (p == NULL)
      continue;

    auto* pGroup = dynamic_cast<CModelParameterGroup*>(p);
    if (pGroup)
    {
      _removeFixedElementsFromSet(pGroup);
      continue;
    }
    if (p->getSimulationType() == CModelEntity::Status::FIXED)
    {
      toBeRemoved.push_back(p);
    }
  }

  for (auto* p : toBeRemoved)
  {
    group->remove(p);
  }
}

void loadCommon()
{
  auto* pModel = pDataModel->getModel();
  pModel->applyInitialValues();
  newSnapshotFromModel(pModel, kResetAllSnapshot);
  _removeFixedElementsFromSet(newSnapshotFromModel(pModel, kResetSnapshot));
}

std::string loadCombineArchive(const std::string& modelFile)
{
  try
  {
    destroyAPI();
    initCps();

    CCopasiMessage::clearDeque();

    if (!pDataModel->openCombineArchive(modelFile, NULL, true))
    {
      CCopasiMessage message(CCopasiMessage::ERROR, "Error loading model");
      ordered_json modelInfo;
      modelInfo["status"] = "error";
      modelInfo["messages"] = keptMessages();
      return modelInfo.dump(mIndent);
    }

    loadCommon();
  }
  catch (CCopasiException& e)
  {
    ordered_json modelInfo;
    modelInfo["status"] = "error";
    modelInfo["messages"] = keptMessages();
    return modelInfo.dump(mIndent);
  }
  catch (std::exception& e)
  {
    ordered_json modelInfo;
    modelInfo["status"] = "error";
    modelInfo["messages"] = e.what();
    return modelInfo.dump(mIndent);
  }

  return buildModelInfo().dump(mIndent);
}

std::string loadFromFile(const std::string& modelFile)
{
  try
  {
    destroyAPI();
    initCps();

    CCopasiMessage::clearDeque();

    if (!pDataModel->loadModel(modelFile, NULL, true))
      if (!pDataModel->importSBML(modelFile))
      {
        CCopasiMessage message(CCopasiMessage::ERROR, "Error loading model");
        ordered_json modelInfo;
        modelInfo["status"] = "error";
        modelInfo["messages"] = keptMessages();
        return modelInfo.dump(mIndent);
      }

    loadCommon();
  }
  catch (CCopasiException& e)
  {
    ordered_json modelInfo;
    modelInfo["status"] = "error";
    modelInfo["messages"] = keptMessages();
    return modelInfo.dump(mIndent);
  }
  catch (std::exception& e)
  {
    ordered_json modelInfo;
    modelInfo["status"] = "error";
    modelInfo["messages"] = e.what();
    return modelInfo.dump(mIndent);
  }

  return buildModelInfo().dump(mIndent);
}

std::string loadModel(const std::string& cpsCode)
{
  try
  {
    destroyAPI();
    initCps();

    CCopasiMessage::clearDeque();

    if (!pDataModel->loadFromString(cpsCode))
      if (!pDataModel->importSBMLFromString(cpsCode))
      {
        CCopasiMessage message(CCopasiMessage::ERROR, "Error loading model");
        ordered_json modelInfo;
        modelInfo["status"] = "error";
        modelInfo["messages"] = keptMessages();
        return modelInfo.dump(mIndent);
      }

    loadCommon();
  }
  catch (CCopasiException& e)
  {
    ordered_json modelInfo;
    modelInfo["status"] = "error";
    modelInfo["messages"] = keptMessages();
    return modelInfo.dump(mIndent);
  }
  catch (std::exception& e)
  {
    ordered_json modelInfo;
    modelInfo["status"] = "error";
    modelInfo["messages"] = e.what();
    return modelInfo.dump(mIndent);
  }

  return buildModelInfo().dump(mIndent);
}

std::string newModel()
{
  try
  {
    destroyAPI();
    initCps();

    CCopasiMessage::clearDeque();

    pDataModel->newModel(nullptr, true);

    loadCommon();
  }
  catch (CCopasiException& e)
  {
    ordered_json modelInfo;
    modelInfo["status"] = "error";
    modelInfo["messages"] = keptMessages();
    return modelInfo.dump(mIndent);
  }
  catch (std::exception& e)
  {
    ordered_json modelInfo;
    modelInfo["status"] = "error";
    modelInfo["messages"] = e.what();
    return modelInfo.dump(mIndent);
  }

  return buildModelInfo().dump(mIndent);
}

// A file in the temp directory (MEMFS /tmp in the browser) that is removed
// when the object goes out of scope, on success and error paths alike.
class TempFile
{
public:
  explicit TempFile(const std::string& extension)
  {
    static unsigned long counter = 0;
    std::random_device rd;
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::temp_directory_path(ec);
    if (ec)
      dir = ".";
    std::ostringstream name;
    name << "copasijs-" << ++counter << "-" << std::hex << rd() << extension;
    mPath = (dir / name.str()).string();
  }

  ~TempFile()
  {
    std::error_code ec;
    std::filesystem::remove(mPath, ec);
  }

  TempFile(const TempFile&) = delete;
  TempFile& operator=(const TempFile&) = delete;

  const std::string& path() const { return mPath; }

private:
  std::string mPath;
};

static bool readBinaryFile(const std::string& fileName, std::string& content)
{
  std::ifstream in(std::filesystem::u8path(fileName), std::ios::binary);
  if (!in)
    return false;
  std::ostringstream buffer;
  buffer << in.rdbuf();
  content = buffer.str();
  return !in.bad();
}

static bool writeBinaryFile(const std::string& fileName, const std::string& content)
{
  std::ofstream out(std::filesystem::u8path(fileName), std::ios::binary | std::ios::trunc);
  if (!out)
    return false;
  out.write(content.data(), static_cast<std::streamsize>(content.size()));
  out.close();
  return !out.fail();
}

static void addError(const std::string& text)
{
  CCopasiMessage(CCopasiMessage::ERROR, "%s", text.c_str());
}

// Reads an optional key of a JSON object (bool, integer or string): missing
// or null gives the fallback; a value of another JSON type throws
// std::invalid_argument naming the key.
template <typename T>
static T optionalJsonValue(const ordered_json& object, const char* key, T fallback)
{
  auto it = object.find(key);
  if (it == object.end() || it->is_null())
    return fallback;

  if constexpr (std::is_same_v<T, bool>)
  {
    if (!it->is_boolean())
      throw std::invalid_argument(std::string("'") + key + "' must be true or false");
  }
  else if constexpr (std::is_integral_v<T>)
  {
    if (!it->is_number_integer())
      throw std::invalid_argument(std::string("'") + key + "' must be an integer");
  }
  else
  {
    if (!it->is_string())
      throw std::invalid_argument(std::string("'") + key + "' must be a string");
  }

  return it->get<T>();
}

// saveModel; isBinary tells the JS binding whether to return bytes. Each
// type reads only its own options, so keys of other types are ignored.
static std::string saveModelImpl(const std::string& optionsText, bool* isBinary)
{
  if (isBinary != nullptr)
    *isBinary = false;

  CCopasiMessage::clearDeque();

  if (pDataModel == nullptr || pDataModel->getModel() == nullptr)
  {
    addError("saveModel: no model loaded");
    return {};
  }

  std::string type;

  try
  {
    ordered_json options = ordered_json::object();
    if (!optionsText.empty())
    {
      try
      {
        options = ordered_json::parse(optionsText);
      }
      catch (std::exception& e)
      {
        throw std::invalid_argument(std::string("Invalid options JSON: ") + e.what());
      }
    }
    if (!options.is_object())
      throw std::invalid_argument("Options must be a JSON object");

    type = optionalJsonValue<std::string>(options, "type", "copasi");
    std::transform(type.begin(), type.end(), type.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    std::string result;

    if (type == "copasi")
    {
      result = pDataModel->saveModelToString(nullptr);
    }
    else if (type == "sbml")
    {
      const int level = optionalJsonValue(options, "level", 3);
      const int version = optionalJsonValue(options, "version", 1);
      result = pDataModel->exportSBMLToString(nullptr, level, version);
    }
    else if (type == "sedml")
    {
      const int level = optionalJsonValue(options, "level", 1);
      const int version = optionalJsonValue(options, "version", 4);
      const std::string location = optionalJsonValue<std::string>(options, "model_location", "model.xml");
      if (location.empty())
        throw std::invalid_argument("Option 'model_location' must not be empty");
      result = pDataModel->exportSEDMLToString(nullptr, level, version, location);
    }
    else if (type == "combine")
    {
      const bool includeCopasi = optionalJsonValue(options, "include_copasi", true);
      const bool includeSbml = optionalJsonValue(options, "include_sbml", true);
      const bool includeData = optionalJsonValue(options, "include_data", true);
      const bool includeSedml = optionalJsonValue(options, "include_sedml", false);
      // level / version are those of the SBML file
      const int level = optionalJsonValue(options, "level", 3);
      const int version = optionalJsonValue(options, "version", 1);
      const int sedmlLevel = optionalJsonValue(options, "sedml_level", 1);
      const int sedmlVersion = optionalJsonValue(options, "sedml_version", 4);

      if (!includeCopasi && !includeSbml)
        throw std::invalid_argument("A COMBINE archive needs include_copasi or include_sbml");
      if (includeSedml && !includeSbml)
        throw std::invalid_argument("include_sedml needs include_sbml (the SED-ML refers to the SBML file)");

      TempFile archive(".omex");
      if (!pDataModel->exportCombineArchive(archive.path(), includeCopasi, includeSbml,
                                            includeData, includeSedml, true, nullptr,
                                            level, version, sedmlLevel, sedmlVersion))
      {
        addError("saveModel: exporting the COMBINE archive failed");
        return {};
      }
      if (!readBinaryFile(archive.path(), result))
      {
        addError("saveModel: reading the COMBINE archive failed");
        return {};
      }
      if (isBinary != nullptr)
        *isBinary = true;
    }
    else
    {
      throw std::invalid_argument("Unknown type '" + type + "', expected copasi, sbml, sedml or combine");
    }

    if (result.empty())
      addError("saveModel: exporting the model as " + type + " failed");

    return result;
  }
  catch (CCopasiException&)
  {
    addError("saveModel: exporting the model as " + type + " failed");
  }
  catch (std::exception& e)
  {
    addError(std::string("saveModel: ") + e.what());
  }

  if (isBinary != nullptr)
    *isBinary = false;
  return {};
}

std::string saveModel(const std::string& options)
{
  return saveModelImpl(options, nullptr);
}

std::string loadCombineArchiveFromBytes(const std::string& bytes)
{
  auto fail = [](const std::string& text)
  {
    CCopasiMessage::clearDeque();
    addError(text);
    ordered_json modelInfo;
    modelInfo["status"] = "error";
    modelInfo["messages"] = keptMessages();
    return modelInfo.dump(mIndent);
  };

  if (bytes.empty())
    return fail("loadCombineArchive: no archive data");

  TempFile archive(".omex");
  if (!writeBinaryFile(archive.path(), bytes))
    return fail("loadCombineArchive: writing the archive to a temporary file failed");

  return loadCombineArchive(archive.path());
}

void reset()
{
  if (pDataModel == nullptr)
    initCps();

  auto* pModel = pDataModel ? pDataModel->getModel() : nullptr;
  auto* set = getNamedParameterSet(pModel, kResetSnapshot);
  if (set == nullptr || pModel == nullptr)
    return;
  set->updateModel();
  pModel->applyInitialValues();
}

void resetAll()
{
  if (pDataModel == nullptr)
    initCps();

  auto* pModel = pDataModel ? pDataModel->getModel() : nullptr;
  auto* set = getNamedParameterSet(pModel, kResetAllSnapshot);
  if (set == nullptr || pModel == nullptr)
    return;
  set->updateModel();
  pModel->applyInitialValues();
}

namespace
{
size_t initialStateTimeIndex(const CMathContainer& container);
}

void updateInitialState()
{
  ensureModel();
  auto* pModel = pDataModel ? pDataModel->getModel() : nullptr;
  if (pModel == nullptr)
    return;

  // like CModel::stateToIntialState, but the model keeps its initial time
  // (as after a run), so the next simulate() still starts at it
  pModel->compileIfNecessary(nullptr);
  auto& container = pModel->getMathContainer();
  const size_t timeIndex = initialStateTimeIndex(container);
  container.fetchInitialState();
  const double initialTime = container.getInitialState()[timeIndex];

  container.fetchState();
  container.setInitialState(container.getState(false));
  container.getInitialState()[timeIndex] = initialTime;
  container.updateInitialValues(CCore::Framework::ParticleNumbers);
  container.pushInitialState();
  pModel->refreshActiveParameterSet();

  // the new initial state is what reset() returns to; resetAll() still goes
  // back to the model as loaded or last changed by applyModelChanges
  if (auto* set = getNamedParameterSet(pModel, kResetSnapshot))
    set->refreshFromModel(false);
}

void applyInitialState()
{
  ensureModel();
  auto* pModel = pDataModel ? pDataModel->getModel() : nullptr;
  if (pModel == nullptr)
    return;

  pModel->compileIfNecessary(nullptr);
  pModel->applyInitialValues();
}

static bool settingsError(const std::string& function, const std::string& error);
static bool checkMethodName(const CCopasiTask& task, const ordered_json& settings, CTaskEnum::Method& type, std::string& error);

bool setMethod(const std::string& taskName, const std::string& methodName)
{
  ensureModel();

  auto& taskList = *pDataModel->getTaskList();
  if (taskList.getIndex(taskName) == C_INVALID_INDEX)
    return settingsError("setMethod", "unknown task '" + taskName + "'");

  auto& task = (*pDataModel->getTaskList())[taskName];

  // the same check as the settings functions
  ordered_json settings;
  settings["method"]["name"] = methodName;
  CTaskEnum::Method type;
  std::string error;
  if (!checkMethodName(task, settings, type, error))
    return settingsError("setMethod", error);

  // UnsetMethod: the name of the current method, nothing to change
  if (type == CTaskEnum::Method::UnsetMethod)
    return true;

  return task.setMethodType(type);
}

bool runTask(const std::string& taskName, bool useInitialValues)
{
  ensureModel();

  auto& taskList = *pDataModel->getTaskList();
  if (taskList.getIndex(taskName) == C_INVALID_INDEX)
    return false;

  auto& task = (*pDataModel->getTaskList())[taskName];
  if (!task.initialize(CCopasiTask::OUTPUT_UI, pDataModel, NULL))
    return false;

  if (!task.process(useInitialValues))
    return false;

  if (!task.restore())
    return false;

  return true;
}

std::string convertToIrreversible()
{
  ensureModel();
  auto* pModel = pDataModel->getModel();
  if (!pModel)
  {
    ordered_json modelInfo;
    modelInfo["status"] = "error";
    modelInfo["messages"] = "no model loaded";
    return modelInfo.dump(mIndent);
  }

  CCopasiMessage::clearDeque();

  // the conversion is a model change: rebase the reset snapshots as
  // applyModelChanges does. The reactions it creates have new names (e.g.
  // "v1 (forward)"), which also tells them apart from deleted reactions whose
  // address they may reuse.
  auto resetReference = captureResetReference(pModel);
  std::set<std::string> reactionsBefore;
  for (const auto& reaction : pModel->getReactions())
    reactionsBefore.insert(reaction.getObjectName());

  bool result = pModel->convert2NonReversible();

  pModel->forceCompile(NULL);

  for (const auto& reaction : pModel->getReactions())
    if (reactionsBefore.count(reaction.getObjectName()) == 0)
      resetReference.created.insert(&reaction);

  clearLists();
  pModel->applyInitialValues();
  rebaseResetSnapshots(pModel, resetReference);

  if (!result)
  {
    ordered_json modelInfo;
    modelInfo["status"] = "error";
    modelInfo["messages"] = keptMessages();
    return modelInfo.dump(mIndent);
  }

  return buildModelInfo().dump(mIndent);
}

// Reports why a settings function failed in COPASI's message queue.
static bool settingsError(const std::string& function, const std::string& error)
{
  CCopasiMessage(CCopasiMessage::ERROR, "%s: %s", function.c_str(), error.c_str());
  return false;
}

// Checks "method": {"name": ...} against the methods the task allows.
// type is UnsetMethod if no name is given.
static bool checkMethodName(const CCopasiTask& task, const ordered_json& settings, CTaskEnum::Method& type, std::string& error)
{
  type = CTaskEnum::Method::UnsetMethod;
  if (!settings.is_object() || !settings.contains("method"))
    return true;

  const auto& method = settings["method"];
  if (!method.is_object() || !method.contains("name"))
    return true;

  const auto& name = method["name"];
  if (!name.is_string())
  {
    error = "method name must be a string";
    return false;
  }

  // the name the getters write is the method object's name, which is not
  // always a method name (Cross Section's LSODA method is "Cross Section
  // Finder"): the current method's name means "keep the method"
  const auto* current = task.getMethod();
  if (current != nullptr && name.get<std::string>() == current->getObjectName())
    return true;

  type = CTaskEnum::MethodName.toEnum(name.get<std::string>(), CTaskEnum::Method::UnsetMethod);
  if (type == CTaskEnum::Method::UnsetMethod || !task.getValidMethods().isValid(type))
  {
    error = "'" + name.get<std::string>() + "' is not a method of the task '" + task.getObjectName() + "'";
    return false;
  }

  return true;
}

bool setTaskSettings(const std::string& taskName, const std::string& settingsJson)
{
  ordered_json settings;
  try
  {
    settings = ordered_json::parse(settingsJson);
  }
  catch (const std::exception& e)
  {
    return false;
  }

  ensureModel();

  auto& taskList = *pDataModel->getTaskList();
  if (taskList.getIndex(taskName) == C_INVALID_INDEX)
    return false;

  auto& task = (*pDataModel->getTaskList())[taskName];

  // tasks with their own settings function take the same format and more
  switch (task.getType())
  {
  case CTaskEnum::Task::optimization:
    return setOptSettings(settingsJson);
  case CTaskEnum::Task::mca:
    return setMcaSettings(settingsJson);
  case CTaskEnum::Task::lna:
    return setLNASettings(settingsJson);
  case CTaskEnum::Task::scan:
    return setScanSettings(settingsJson);
  case CTaskEnum::Task::sens:
    return setSensitivitySettings(settingsJson);
  default:
    break;
  }

  auto* problem = task.getProblem();
  if (!problem)
    return false;

  CTaskEnum::Method methodType;
  std::string error;
  if (!checkMethodName(task, settings, methodType, error))
    return settingsError("setTaskSettings", error);

  ordered_json problemSettings = settings;
  if (jsonHas(settings, "problem"))
    problemSettings = settings["problem"];
  setGroupFromJson(problem, problemSettings);

  // Handle specific settings that may not be covered by the group
  if (auto* trajProblem = dynamic_cast<CTrajectoryProblem*>(problem))
  {
    if (jsonHas(problemSettings, "Duration"))
      trajProblem->setDuration(problemSettings["Duration"].get<double>());
    if (jsonHas(problemSettings, "StepNumber"))
      trajProblem->setStepNumber(problemSettings["StepNumber"].get<int>());
    if (jsonHas(problemSettings, "StepSize"))
      trajProblem->setStepSize(problemSettings["StepSize"].get<double>());
    if (jsonHas(problemSettings, "OutputStartTime"))
      trajProblem->setOutputStartTime(problemSettings["OutputStartTime"].get<double>());
  }

  if (jsonHas(settings, "update_model"))
    task.setUpdateModel(settings["update_model"].get<bool>());
  if (jsonHas(settings, "scheduled"))
    task.setScheduled(settings["scheduled"].get<bool>());

  if (jsonHas(settings, "method"))
  {
    auto& m = settings["method"];
    if (methodType != CTaskEnum::Method::UnsetMethod)
      task.setMethodType(methodType);
    auto* method = task.getMethod();
    setGroupFromJson(method, m);
  }

  return true;
}

void applyYaml(ordered_json& yaml)
{
  auto* task = getTaskPtr<CTrajectoryTask>("Time-Course");
  if (task == nullptr)
    return;

  auto* problem = dynamic_cast<CTrajectoryProblem*>(task->getProblem());

  if (jsonHas(yaml, "update_model"))
    task->setUpdateModel(yaml["update_model"].get<bool>());

  if (jsonHas(yaml, "problem") && problem != nullptr)
  {
    auto& p = yaml["problem"];
    setGroupFromJson(problem, p);

    // need to take extra care with step number / stepsize
    // as those might not be honored if set via group
    if (jsonHas(p, "Duration"))
      problem->setDuration(p["Duration"].get<double>());
    if (jsonHas(p, "StepNumber"))
      problem->setStepNumber(p["StepNumber"].get<int>());
    if (jsonHas(p, "StepSize"))
      problem->setStepSize(p["StepSize"].get<double>());
    if (jsonHas(p, "OutputStartTime"))
      problem->setOutputStartTime(p["OutputStartTime"].get<double>());
  }

  if (jsonHas(yaml, "method"))
  {
    auto& m = yaml["method"];
    if (jsonHas(m, "name"))
      task->setMethodType(CTaskEnum::MethodName.toEnum(m["name"].get<string>()));
    auto* method = task->getMethod();
    setGroupFromJson(method, m);
  }

  if (jsonHas(yaml, "initial_values"))
  {
    auto& iv = yaml["initial_values"];
    auto* model = pDataModel->getModel();
    if (model == nullptr)
      return;
    for (auto& [key, value] : iv.items())
    {
      if (!value.is_number())
        continue;
      setValueByName(key, value.get<double>());
    }
  }
}

void ensureModel()
{
  if (pDataModel == nullptr)
  {
    if (initCps() != 0)
      return;
  }

  auto* list = CRootContainer::getDatamodelList();
  if (list == nullptr || list->size() == 0)
    return;

  pDataModel = &(*list)[0];
}

std::vector<std::vector<double>> getSimulationResults2D()
{
  if (mpDataHandler != nullptr)
    return mpDataHandler->getDuringData();

  auto* task = getTaskPtr<CTrajectoryTask>("Time-Course");
  if (task == nullptr)
    return {};

  auto& ts = task->getTimeSeries();

  std::vector<std::vector<double>> results;
  for (int i = 0; i < ts.getRecordedSteps(); ++i)
  {
    std::vector<double> row;
    for (int j = 0; j < ts.getNumVariables(); ++j)
    {
      row.push_back(ts.getConcentrationData(i, j));
    }
    results.push_back(row);
  }
  return results;
}

static void ensureSimulationMatrix()
{
  if (mSimulationMatrixValid)
    return;

  mSimulationMatrix.clear();
  mSimulationMatrixRows = 0;
  mSimulationMatrixCols = 0;

  if (mSimulationRecorded && mpDataHandler != nullptr)
  {
    const auto& data = mpDataHandler->getDuringData();
    mSimulationMatrixRows = data.size();
    mSimulationMatrixCols = mSelectionList.size();
    mSimulationMatrix.assign(mSimulationMatrixRows * mSimulationMatrixCols,
      std::numeric_limits<double>::quiet_NaN());
    for (size_t row = 0; row < mSimulationMatrixRows; ++row)
    {
      const auto& values = data[row];
      const size_t count = std::min(mSimulationMatrixCols, values.size());
      if (count == 0)
        continue;
      std::memcpy(mSimulationMatrix.data() + row * mSimulationMatrixCols,
        values.data(), count * sizeof(double));
    }
  }
  else if (mSimulationRecorded)
  {
    auto* task = getTaskPtr<CTrajectoryTask>("Time-Course");
    if (task != nullptr)
    {
      const auto& ts = task->getTimeSeries();
      mSimulationMatrixRows = ts.getRecordedSteps();
      mSimulationMatrixCols = ts.getNumVariables();
      mSimulationMatrix.resize(mSimulationMatrixRows * mSimulationMatrixCols);
      for (size_t row = 0; row < mSimulationMatrixRows; ++row)
      {
        for (size_t col = 0; col < mSimulationMatrixCols; ++col)
          mSimulationMatrix[row * mSimulationMatrixCols + col] = ts.getConcentrationData(row, col);
      }
    }
  }

  mSimulationMatrixValid = true;
}

size_t getSimulationMatrixRows()
{
  ensureSimulationMatrix();
  return mSimulationMatrixRows;
}

size_t getSimulationMatrixCols()
{
  ensureSimulationMatrix();
  return mSimulationMatrixCols;
}

const std::vector<double>& getSimulationMatrixData()
{
  ensureSimulationMatrix();
  return mSimulationMatrix;
}

std::vector<std::vector<double>> convertCEigen(const CEigen& eValues)
{
  std::vector<std::vector<double>> values;

  auto& imag = eValues.getI();
  auto& real = eValues.getR();

  for (size_t i = 0; i < imag.size(); ++i)
  {
    std::vector<double> row;
    row.push_back(real[i]);
    row.push_back(imag[i]);
    values.push_back(row);
  }

  return values;
}

std::vector<std::vector<double>> convertCArray(CArrayInterface* pArray)
{
  std::vector<std::vector<double>> values;
  if (pArray == NULL || pArray->dimensionality() != 2)
    return values;

  auto arrayDim = pArray->size();

  for (size_t i = 0; i < arrayDim[0]; ++i)
  {
    std::vector<double> row;
    for (size_t j = 0; j < arrayDim[1]; ++j)
    {
      CArrayInterface::index_type idx = { i, j };
      row.push_back((*pArray)[idx]);
    }
    values.push_back(row);
  }

  return values;
}

ordered_json convertDataArray(const CDataArray* pArray)
{
  ordered_json result;

  if (pArray == NULL)
    return result;

  switch (pArray->dimensionality())
  {
  case 1:
  {
    std::vector<std::string> rows = pArray->getAnnotationsString(0);
    std::vector<std::vector<double>> values = convertCArray(const_cast<CArrayInterface*>(pArray->getArray()));

    result["rows"] = rows;
    result["values"] = values;
    break;

  }
  case 2:
  {
    std::vector<std::string> columns = pArray->getAnnotationsString(1);
    std::vector<std::string> rows = pArray->getAnnotationsString(0);
    std::vector<std::vector<double>> values = convertCArray(const_cast<CArrayInterface*>(pArray->getArray()));

    result["columns"] = columns;
    result["rows"] = rows;
    result["values"] = values;
    break;
  }
  default:
    CCopasiMessage(CCopasiMessage::WARNING, "Data array has unsupported dimensionality: %d", pArray->dimensionality());
    break;
  }

  return result;
}

static CSteadyStateTask* getSteadyStateTask()
{
  return getTaskPtr<CSteadyStateTask>("Steady-State");
}

static CMCAMethod* getMcaMethod()
{
  auto* task = getTaskPtr<CMCATask>("Metabolic Control Analysis");
  return task ? dynamic_cast<CMCAMethod*>(task->getMethod()) : nullptr;
}

static COptProblem* getOptProblem()
{
  auto* task = getTaskPtr<COptTask>("Optimization");
  return task ? dynamic_cast<COptProblem*>(task->getProblem()) : nullptr;
}

static CFitProblem* getFitProblem()
{
  auto* task = getTaskPtr<CFitTask>("Parameter Estimation");
  return task ? dynamic_cast<CFitProblem*>(task->getProblem()) : nullptr;
}

std::string getJacobian()
{
  auto* task = getSteadyStateTask();
  if (task == nullptr)
    return convertDataArray(nullptr).dump(mIndent);

  return convertDataArray(task->getJacobianAnnotated()).dump(mIndent);
}

std::string getStoichiometryMatrix(bool reduced /*= false*/)
{
  ensureModel();
  if (pDataModel == nullptr || pDataModel->getModel() == nullptr)
    return convertDataArray(nullptr).dump(mIndent);

  auto* pMatrix = reduced ? pDataModel->getModel()->getRedStoiAnnotation() : pDataModel->getModel()->getStoiAnnotation();

  return convertDataArray(pMatrix).dump(mIndent);
}

std::string getLinkMatrix()
{
  ensureModel();
  if (pDataModel == nullptr || pDataModel->getModel() == nullptr)
    return convertDataArray(nullptr).dump(mIndent);

  return convertDataArray(pDataModel->getModel()->getLAnnotation()).dump(mIndent);
}

std::vector<std::vector<double>> getJacobian2D()
{
  auto* task = getSteadyStateTask();
  if (task == nullptr)
    return {};

  auto* pMatrix = task->getJacobianAnnotated();
  if (pMatrix == nullptr)
    return {};

  return convertCArray(pMatrix->getArray());
}

std::vector<std::vector<double>> getEigenValues2D()
{
  auto* task = getSteadyStateTask();
  if (task == nullptr)
    return {};

  return convertCEigen(task->getEigenValues());
}

std::string getJacobianReduced()
{
  auto* task = getSteadyStateTask();
  if (task == nullptr)
    return convertDataArray(nullptr).dump(mIndent);

  return convertDataArray(task->getJacobianXAnnotated()).dump(mIndent);
}

std::vector<std::vector<double>> getJacobianReduced2D()
{
  auto* task = getSteadyStateTask();
  if (task == nullptr)
    return {};

  auto* pMatrix = task->getJacobianXAnnotated();
  if (pMatrix == nullptr)
    return {};

  return convertCArray(pMatrix->getArray());
}

std::vector<std::vector<double>> getEigenValuesReduced2D()
{
  auto* task = getSteadyStateTask();
  if (task == nullptr)
    return {};

  return convertCEigen(task->getEigenValuesReduced());
}

std::string getFluxControlCoefficients(bool scaled)
{
  auto* method = getMcaMethod();
  if (method == nullptr)
    return convertDataArray(nullptr).dump(mIndent);

  auto* pMatrix = scaled ? method->getScaledFluxCCAnn() : method->getUnscaledFluxCCAnn();
  return convertDataArray(pMatrix).dump(mIndent);
}

std::vector<std::vector<double>> getFluxControlCoefficients2D(bool scaled)
{
  auto* method = getMcaMethod();
  if (method == nullptr)
    return {};

  auto* pMatrix = scaled ? method->getScaledFluxCCAnn() : method->getUnscaledFluxCCAnn();
  return pMatrix ? convertCArray(pMatrix->getArray()) : std::vector<std::vector<double>>{};
}

std::string getConcentrationControlCoefficients(bool scaled)
{
  auto* method = getMcaMethod();
  if (method == nullptr)
    return convertDataArray(nullptr).dump(mIndent);

  auto* pMatrix = scaled ? method->getScaledConcentrationCCAnn() : method->getUnscaledConcentrationCCAnn();
  return convertDataArray(pMatrix).dump(mIndent);
}

std::vector<std::vector<double>> getConcentrationControlCoefficients2D(bool scaled)
{
  auto* method = getMcaMethod();
  if (method == nullptr)
    return {};

  auto* pMatrix = scaled ? method->getScaledConcentrationCCAnn() : method->getUnscaledConcentrationCCAnn();
  return pMatrix ? convertCArray(pMatrix->getArray()) : std::vector<std::vector<double>>{};
}

std::string getElasticities(bool scaled)
{
  auto* method = getMcaMethod();
  if (method == nullptr)
    return convertDataArray(nullptr).dump(mIndent);

  auto* pMatrix = scaled ? method->getScaledElasticitiesAnn() : method->getUnscaledElasticitiesAnn();
  return convertDataArray(pMatrix).dump(mIndent);
}

std::vector<std::vector<double>> getElasticities2D(bool scaled)
{
  auto* method = getMcaMethod();
  if (method == nullptr)
    return {};

  auto* pMatrix = scaled ? method->getScaledElasticitiesAnn() : method->getUnscaledElasticitiesAnn();
  return pMatrix ? convertCArray(pMatrix->getArray()) : std::vector<std::vector<double>>{};
}

double steadyState(bool stabilityAnalysis, bool forceUpdateModel)
{
  auto* task = getSteadyStateTask();
  if (task == nullptr)
    return std::numeric_limits<double>::quiet_NaN();

  if (forceUpdateModel)
    task->setUpdateModel(forceUpdateModel);

  auto* problem = dynamic_cast<CSteadyStateProblem*>(task->getProblem());
  if (problem == nullptr)
    return std::numeric_limits<double>::quiet_NaN();
  problem->setStabilityAnalysisRequested(stabilityAnalysis);

  if (!task->initialize(CCopasiTask::OUTPUT_UI, pDataModel, nullptr))
    return std::numeric_limits<double>::quiet_NaN();

  if (!task->process(false))
    return std::numeric_limits<double>::quiet_NaN();

  if (!task->restore())
    return std::numeric_limits<double>::quiet_NaN();

  auto* method = dynamic_cast<CSteadyStateMethod*>(task->getMethod());
  if (method == nullptr)
    return std::numeric_limits<double>::quiet_NaN();
  auto log = method->getMethodLog();

  auto pos = log.rfind("Rate: ");
  if (pos == std::string::npos)
    return std::numeric_limits<double>::quiet_NaN();
  pos += 6;
  auto end = log.find("\n", pos);
  if (end == std::string::npos)
    return std::numeric_limits<double>::quiet_NaN();
  auto rate = log.substr(pos, end - pos);
  try
  {
    return std::stod(rate);
  }
  catch (const std::exception&)
  {
    return std::numeric_limits<double>::quiet_NaN();
  }
}

std::string getSteadyStateStatus()
{
  auto* task = getSteadyStateTask();
  if (task == nullptr)
    return "A steady state with given resolution couldn't be found.";

  auto& result = task->getResult();

  if (result == CSteadyStateMethod::found)
    return "A steady state with given resolution was found.";
  else if (result == CSteadyStateMethod::notFound)
    return "No steady state with given resolution was found!";
  else if (result == CSteadyStateMethod::foundEquilibrium)
    return "An equilibrium steady state (zero fluxes) was found.";
  else if (result == CSteadyStateMethod::foundNegative)
    return "An invalid steady state (negative concentrations) was found.";
  else
    return "A steady state with given resolution couldn't be found.";
}

std::string getStabilityAnalysis()
{
  auto* task = getSteadyStateTask();
  if (task == nullptr)
    return "";

  std::stringstream ss;
  ss << task->getEigenValuesReduced();
  return ss.str();
}

std::string getSteadyStateProtocol()
{
  auto* task = getSteadyStateTask();
  if (task == nullptr)
    return "No steady state method available.";

  auto pMethod = dynamic_cast<CSteadyStateMethod*>(task->getMethod());
  if (!pMethod)
    return "No steady state method available.";

  return pMethod->getMethodLog();
}

bool computeMca(bool performSteadyState, bool updateModel)
{
  auto* task = getTaskPtr<CMCATask>("Metabolic Control Analysis");
  if (task == nullptr)
    return false;

  task->setUpdateModel(updateModel);

  auto* problem = dynamic_cast<CMCAProblem*>(task->getProblem());
  if (problem == nullptr)
    return false;
  problem->setSteadyStateRequested(performSteadyState);

  if (!task->initialize(CCopasiTask::OUTPUT_UI, pDataModel, nullptr))
    return false;

  if (!task->process(false))
    return false;

  if (!task->restore())
    return false;

  return true;
}

std::string getMcaProtocol()
{
  std::stringstream str;
  auto* task = getTaskPtr<CMCATask>("Metabolic Control Analysis");
  if (!task)
    return std::string();

  task->printResult(&str);
  return str.str();
}

static void mergeSteadyStateMethodSettings(ordered_json& yaml)
{
  auto* pSteadyState = getTaskPtr<CSteadyStateTask>("Steady-State");
  if (pSteadyState == nullptr || pSteadyState->getMethod() == nullptr)
    return;

  if (!yaml.contains("method") || !yaml["method"].is_object())
    yaml["method"] = ordered_json::object();

  auto methodObj = convertGroupToJson(pSteadyState->getMethod());
  for (auto& [key, value] : methodObj.items())
  {
    if (!yaml["method"].contains(key))
      yaml["method"][key] = value;
  }
}

static void applyTaskAndSteadyStateMethodSettings(CCopasiTask* task, const ordered_json& settings, bool applySteadyState)
{
  if (!jsonHas(settings, "method"))
    return;

  ordered_json methodSettings = settings["method"];
  if (task != nullptr && task->getMethod() != nullptr)
    setGroupFromJson(task->getMethod(), methodSettings);

  if (!applySteadyState)
    return;

  auto* pSteadyState = getTaskPtr<CSteadyStateTask>("Steady-State");
  if (pSteadyState != nullptr && pSteadyState->getMethod() != nullptr)
    setGroupFromJson(pSteadyState->getMethod(), methodSettings);
}

std::string getMcaSettings()
{
  auto* task = getTaskPtr<CMCATask>("Metabolic Control Analysis");
  if (!task)
    return std::string();

  auto* pProblem = dynamic_cast<CMCAProblem*>(task->getProblem());
  if (!pProblem)
    return std::string();

  ordered_json yaml;

  yaml["update_model"] = task->isUpdateModel();
  yaml["scheduled"] = task->isScheduled();
  yaml["steady_state_requested"] = pProblem->isSteadyStateRequested();

  yaml["problem"] = convertGroupToJson(pProblem);

  auto* method = task->getMethod();
  if (method != nullptr)
  {
    yaml["method"] = convertGroupToJson(method);
    yaml["method"]["name"] = method->getObjectName();
  }

  if (pProblem->isSteadyStateRequested())
    mergeSteadyStateMethodSettings(yaml);

  return yaml.dump(mIndent);
}

bool setMcaSettings(const std::string& settingsJson)
{
  auto* task = getTaskPtr<CMCATask>("Metabolic Control Analysis");
  if (!task)
    return false;

  auto* pProblem = dynamic_cast<CMCAProblem*>(task->getProblem());
  if (!pProblem)
    return false;

  ordered_json settings;
  try
  {
    settings = ordered_json::parse(settingsJson);
  }
  catch (const std::exception& e)
  {
    return settingsError("setMcaSettings", std::string("invalid JSON: ") + e.what());
  }

  CTaskEnum::Method methodType;
  std::string error;
  if (!checkMethodName(*task, settings, methodType, error))
    return settingsError("setMcaSettings", error);
  if (methodType != CTaskEnum::Method::UnsetMethod)
    task->setMethodType(methodType);

  if (jsonHas(settings, "update_model"))
    task->setUpdateModel(settings["update_model"].get<bool>());

  if (jsonHas(settings, "scheduled"))
    task->setScheduled(settings["scheduled"].get<bool>());

  if (jsonHas(settings, "steady_state_requested"))
    pProblem->setSteadyStateRequested(settings["steady_state_requested"].get<bool>());

  ordered_json problemSettings = settings;
  if (jsonHas(settings, "problem"))
    problemSettings = settings["problem"];
  setGroupFromJson(pProblem, problemSettings);
  applyTaskAndSteadyStateMethodSettings(task, settings, pProblem->isSteadyStateRequested());
  return true;
}

std::string getLNASettings()
{
  auto* task = getTaskPtr<CLNATask>("Linear Noise Approximation");
  if (!task)
    return std::string();

  auto* pProblem = dynamic_cast<CLNAProblem*>(task->getProblem());
  if (!pProblem)
    return std::string();

  ordered_json yaml;

  yaml["update_model"] = task->isUpdateModel();
  yaml["scheduled"] = task->isScheduled();
  yaml["steady_state_requested"] = pProblem->isSteadyStateRequested();

  yaml["problem"] = convertGroupToJson(pProblem);

  auto* method = task->getMethod();
  if (method != nullptr)
  {
    yaml["method"] = convertGroupToJson(method);
    yaml["method"]["name"] = method->getObjectName();
  }

  if (pProblem->isSteadyStateRequested())
    mergeSteadyStateMethodSettings(yaml);

  return yaml.dump(mIndent);
}

bool setLNASettings(const std::string& settingsJson)
{
  auto* task = getTaskPtr<CLNATask>("Linear Noise Approximation");
  if (!task)
    return false;

  auto* pProblem = dynamic_cast<CLNAProblem*>(task->getProblem());
  if (!pProblem)
    return false;

  ordered_json settings;
  try
  {
    settings = ordered_json::parse(settingsJson);
  }
  catch (const std::exception& e)
  {
    return settingsError("setLNASettings", std::string("invalid JSON: ") + e.what());
  }

  CTaskEnum::Method methodType;
  std::string error;
  if (!checkMethodName(*task, settings, methodType, error))
    return settingsError("setLNASettings", error);
  if (methodType != CTaskEnum::Method::UnsetMethod)
    task->setMethodType(methodType);

  if (jsonHas(settings, "update_model"))
    task->setUpdateModel(settings["update_model"].get<bool>());

  if (jsonHas(settings, "scheduled"))
    task->setScheduled(settings["scheduled"].get<bool>());

  if (jsonHas(settings, "steady_state_requested"))
    pProblem->setSteadyStateRequested(settings["steady_state_requested"].get<bool>());

  ordered_json problemSettings = settings;
  if (jsonHas(settings, "problem"))
    problemSettings = settings["problem"];
  setGroupFromJson(pProblem, problemSettings);
  applyTaskAndSteadyStateMethodSettings(task, settings, pProblem->isSteadyStateRequested());
  return true;
}

static std::string buildLNAStatusMessage(CSteadyStateMethod::ReturnCode status, CLNAMethod::EVStatus eStatus)
{
  if (status == CSteadyStateMethod::found && eStatus == CLNAMethod::allNeg)
    return "Steady State found.";
  if (status == CSteadyStateMethod::foundEquilibrium && eStatus == CLNAMethod::allNeg)
    return "Equilibrium steady state.";
  if (status == CSteadyStateMethod::foundNegative)
    return "Invalid steady state (negative concentrations). No LNA calculated!";
  if (status == CSteadyStateMethod::notFound)
    return "No steady state found. No LNA calculated!";
  if (eStatus == CLNAMethod::nonNegEigenvaluesExist)
    return "The reduced system has non-negative Eigen values! No LNA calculated!";

  return "Unknown LNA status.";
}

bool runLNA(bool useInitialValues)
{
  auto* task = getTaskPtr<CLNATask>("Linear Noise Approximation");
  if (task == nullptr)
    return false;

  if (!task->initialize(CCopasiTask::OUTPUT_UI, pDataModel, nullptr))
    return false;

  if (!task->process(useInitialValues))
    return false;

  if (!task->restore(true))
    return false;

  return true;
}

std::string getLNAResults(bool scaled)
{
  auto* task = getTaskPtr<CLNATask>("Linear Noise Approximation");
  auto* method = task ? dynamic_cast<CLNAMethod*>(task->getMethod()) : nullptr;

  ordered_json result;

  if (method == nullptr)
  {
    result["status"] = "LNA method not available.";
    return result.dump(mIndent);
  }

  result["status"] = buildLNAStatusMessage(method->getSteadyStateStatus(), method->getEigenValueStatus());
  result["covariance_matrix"] = convertDataArray(scaled ? method->getScaledCovarianceMatrixAnn() : method->getUnscaledCovarianceMatrixAnn());
  result["reduced_covariance_matrix"] = convertDataArray(scaled ? method->getScaledCovarianceMatrixReducedAnn() : method->getUnscaledCovarianceMatrixReducedAnn());
  result["reduced_b_matrix"] = convertDataArray(scaled ? method->getScaledBMatrixReducedAnn() : method->getUnscaledBMatrixReducedAnn());

  return result.dump(mIndent);
}

bool runLyapunov(bool useInitialValues)
{
  auto* task = getTaskPtr<CLyapTask>("Lyapunov Exponents");
  if (task == nullptr)
  {
    mLyapunovError = "no Lyapunov Exponents task";
    return false;
  }

  CCopasiMessage::clearDeque();
  bool success = false;
  try
  {
    success = task->initialize(CCopasiTask::OUTPUT_UI, pDataModel, nullptr)
      && task->process(useInitialValues);
  }
  catch (...)
  {
    success = false;
  }

  try
  {
    task->restore(success);
  }
  catch (...)
  {
  }

  if (!success)
  {
    mLyapunovError = keptMessages();
    if (mLyapunovError.empty())
      mLyapunovError = "The Lyapunov exponents could not be calculated.";
    return false;
  }

  mLyapunovError.clear();
  return true;
}

std::string getLyapunovResults()
{
  ordered_json result;
  auto* task = getTaskPtr<CLyapTask>("Lyapunov Exponents");

  if (!mLyapunovError.empty())
  {
    result["status"] = "error";
    result["messages"] = mLyapunovError;
    return result.dump(mIndent);
  }

  if (task == nullptr || !task->resultAvailable())
  {
    result["status"] = "error";
    result["messages"] = "no results";
    return result.dump(mIndent);
  }

  // the task keeps room for at least 10 exponents: report only those calculated
  const auto& exponents = task->exponents();
  size_t count = std::min(task->numberOfExponentsCalculated(), exponents.size());

  result["status"] = "success";
  result["exponents"] = ordered_json::array();
  for (size_t i = 0; i < count; ++i)
    result["exponents"].push_back(exponents[i]);
  result["sum"] = task->sumOfExponents();
  if (task->resultHasDivergence())
    result["divergence"] = task->averageDivergence();

  return result.dump(mIndent);
}

std::string getMoieties()
{
  ordered_json result = ordered_json::array();
  ensureModel();
  auto* pModel = pDataModel != nullptr ? pDataModel->getModel() : nullptr;
  if (pModel == nullptr)
    return result.dump(mIndent);

  const std::string unit = CUnit::prettyPrint(pModel->getQuantityUnit());
  const CMathContainer& container = pModel->getMathContainer();

  // the initial particle number of a species from the math container, which
  // holds the values set since the last compile
  auto initialNumber = [&](const CMetab* pMetab) -> double
  {
    const CMathObject* pObject = container.getMathObject(pMetab->getInitialValueReference());
    if (pObject != nullptr && pObject->getValuePointer() != nullptr)
      return *static_cast<const C_FLOAT64*>(pObject->getValuePointer());
    return pMetab->getInitialValue();
  };

  for (const auto& moiety : pModel->getMoieties())
  {
    const auto& equation = moiety.getEquation();
    if (equation.empty())
      continue;

    // the first member is the dependent species (coefficient 1)
    double number = 0;
    for (const auto& member : equation)
      number += member.first * initialNumber(member.second);

    ordered_json entry;
    entry["dependent_species"] = CMetabNameInterface::getDisplayName(pModel, *equation.front().second, false);
    entry["total_amount"] = number * pModel->getNumber2QuantityFactor();
    entry["total_number"] = number;
    entry["unit"] = unit;
    entry["expression"] = moiety.getDescription(pModel);
    result.push_back(entry);
  }

  return result.dump(mIndent);
}

std::string getElementaryFluxModes()
{
  ordered_json modes = ordered_json::array();
  ensureModel();
  auto* task = getTaskPtr<CEFMTask>("Elementary Flux Modes");
  if (task == nullptr || pDataModel->getModel() == nullptr)
  {
    settingsError("getElementaryFluxModes", "no Elementary Flux Modes task");
    return modes.dump(mIndent);
  }

  // a model without reactions has no modes (the method needs a reaction)
  if (pDataModel->getModel()->getReactions().size() == 0)
    return modes.dump(mIndent);

  CCopasiMessage::clearDeque();
  bool success = false;
  try
  {
    success = task->initialize(CCopasiTask::OUTPUT_UI, pDataModel, nullptr)
      && task->process(true);
  }
  catch (...)
  {
    success = false;
  }

  if (success)
  {
    const auto& reactions = static_cast<const CEFMProblem*>(task->getProblem())->getReorderedReactions();
    const auto& fluxModes = task->getFluxModes();
    for (size_t i = 0; i < fluxModes.size(); ++i)
    {
      const auto& mode = fluxModes[i];

      // one "<coefficient> * <reaction>" line per reaction
      ordered_json names = ordered_json::array();
      std::stringstream description(task->getFluxModeDescription(mode));
      std::string line;
      while (std::getline(description, line))
      {
        while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back())))
          line.pop_back();
        if (!line.empty())
          names.push_back(line);
      }

      // the same reactions as data, with the exact coefficients (the
      // description rounds them to integers)
      ordered_json entries = ordered_json::array();
      for (auto it = mode.begin(); it != mode.end(); ++it)
      {
        ordered_json entry;
        entry["name"] = it->first < reactions.size() ? reactions[it->first]->getObjectName() : std::string();
        entry["coefficient"] = it->second;
        entries.push_back(entry);
      }

      ordered_json json;
      json["index"] = i;
      json["reaction_name"] = names;
      json["reversible"] = mode.isReversible();
      json["net_reaction"] = task->getNetReaction(mode);
      json["internal_species"] = task->getInternalSpecies(mode);
      json["reactions"] = entries;
      modes.push_back(json);
    }
  }
  else
  {
    // the reason stays readable through getMessages()
    auto messages = keptMessages();
    if (messages.empty())
      settingsError("getElementaryFluxModes", "the elementary flux modes could not be calculated");
  }

  try
  {
    task->restore(success);
  }
  catch (...)
  {
  }

  return modes.dump(mIndent);
}

// ---------------------------------------------------------------------------
// Sensitivities task
//
// Settings use the keys of COPASI's Python package basico: sub_task, effect,
// cause and secondary_cause. Effects and causes are object list names (as
// COPASI's GUI shows them), CNs, or display names.

static const std::vector<std::pair<CSensProblem::SubtaskType, std::string>> kSensSubtaskNames = {
  { CSensProblem::SubtaskType::Evaluation, "Evaluation" },
  { CSensProblem::SubtaskType::SteadyState, "Steady State" },
  { CSensProblem::SubtaskType::TimeSeries, "Time Series" },
  { CSensProblem::SubtaskType::ParameterEstimation, "Parameter Estimation" },
  { CSensProblem::SubtaskType::Optimization, "Optimization" },
  { CSensProblem::SubtaskType::CrossSection, "Cross Section" },
};

static bool sensSubtaskFromName(const std::string& name, CSensProblem::SubtaskType& type)
{
  // the task names used elsewhere are accepted too
  if (name == "Steady-State")
  {
    type = CSensProblem::SubtaskType::SteadyState;
    return true;
  }
  if (name == "Time-Course")
  {
    type = CSensProblem::SubtaskType::TimeSeries;
    return true;
  }
  for (const auto& entry : kSensSubtaskNames)
    if (entry.second == name)
    {
      type = entry.first;
      return true;
    }
  return false;
}

static std::string sensSubtaskName(CSensProblem::SubtaskType type)
{
  for (const auto& entry : kSensSubtaskNames)
    if (entry.first == type)
      return entry.second;
  return kSensSubtaskNames[0].second;
}

// the task COPASI uses to decide which object lists a subtask allows
static CTaskEnum::Task sensSubtaskTask(CSensProblem::SubtaskType type)
{
  switch (type)
  {
  case CSensProblem::SubtaskType::SteadyState:
    return CTaskEnum::Task::steadyState;
  case CSensProblem::SubtaskType::TimeSeries:
    return CTaskEnum::Task::timeCourse;
  case CSensProblem::SubtaskType::ParameterEstimation:
    return CTaskEnum::Task::parameterFitting;
  case CSensProblem::SubtaskType::Optimization:
    return CTaskEnum::Task::optimization;
  case CSensProblem::SubtaskType::CrossSection:
    return CTaskEnum::Task::crosssection;
  default:
    return CTaskEnum::Task::UnsetTask;
  }
}

static CSensTask* getSensTask(CSensProblem** ppProblem = nullptr)
{
  auto* task = getTaskPtr<CSensTask>("Sensitivities");
  if (ppProblem != nullptr)
    *ppProblem = task != nullptr ? dynamic_cast<CSensProblem*>(task->getProblem()) : nullptr;
  return task;
}

static std::string sensItemName(const CSensItem& item)
{
  if (!item.isSingleObject())
    return item.getListTypeDisplayName();

  const auto* obj = dynamic_cast<const CDataObject*>(pDataModel->getObject(item.getSingleObjectCN()));
  if (obj == nullptr)
    return item.getSingleObjectCN();
  return obj->getObjectDisplayName();
}

// Converts an effect or cause name to a CSensItem: an object list name, a CN
// or a display name (a non-reference object means its value).
static bool sensItemFromName(const ordered_json& value, CSensItem& item, std::string& error)
{
  if (!value.is_string())
  {
    error = "effects and causes must be names";
    return false;
  }
  auto name = value.get<std::string>();

  for (int i = CObjectLists::EMPTY_LIST; i <= CObjectLists::REDUCED_JACOBIAN_EV_IM; ++i)
    if (CObjectLists::ListTypeName[i] == name && i != CObjectLists::SINGLE_OBJECT)
    {
      item = CSensItem(static_cast<CObjectLists::ListType>(i));
      return true;
    }

  const CDataObject* obj = nullptr;
  if (name.find("CN=") == 0)
  {
    obj = dynamic_cast<const CDataObject*>(pDataModel->getObject(CCommonName(name)));
    if (obj != nullptr && obj->getObjectName().find("[not found]") != std::string::npos)
      obj = nullptr;
  }
  else
  {
    obj = pDataModel->findObjectByDisplayName(name);
    if (obj != nullptr && obj->getObjectType() != "Reference")
      obj = obj->getValueObject();
  }

  if (obj == nullptr)
  {
    error = "cannot resolve '" + name + "' (an object list name, a CN or a display name)";
    return false;
  }

  item = CSensItem(std::string(obj->getCN()));
  return true;
}

static bool sensListAllowed(const CSensItem& item, const std::vector<CObjectLists::ListType>& allowed)
{
  auto type = item.isSingleObject() ? CObjectLists::SINGLE_OBJECT : item.getListType();
  if (type == CObjectLists::EMPTY_LIST)
    return true;
  return std::find(allowed.begin(), allowed.end(), type) != allowed.end();
}

std::string getSensitivitySettings()
{
  CSensProblem* problem = nullptr;
  auto* task = getSensTask(&problem);
  if (task == nullptr || problem == nullptr)
    return "{}";

  ordered_json settings;
  settings["update_model"] = task->isUpdateModel();
  settings["scheduled"] = task->isScheduled();

  auto* method = task->getMethod();
  if (method != nullptr)
  {
    settings["method"] = convertGroupToJson(method);
    settings["method"]["name"] = method->getObjectName();
  }

  settings["sub_task"] = sensSubtaskName(problem->getOldSubTaskType());
  settings["effect"] = sensItemName(problem->getTargetFunctions());
  auto variables = problem->getNumberOfVariables();
  settings["cause"] = variables > 0 ? sensItemName(problem->getVariables(0)) : CObjectLists::ListTypeName[CObjectLists::EMPTY_LIST];
  settings["secondary_cause"] = variables > 1 ? sensItemName(problem->getVariables(1)) : CObjectLists::ListTypeName[CObjectLists::EMPTY_LIST];
  return settings.dump(mIndent);
}

bool setSensitivitySettings(const std::string& json)
{
  const std::string function = "setSensitivitySettings";
  ensureModel();
  CSensProblem* problem = nullptr;
  auto* task = getSensTask(&problem);
  if (task == nullptr || problem == nullptr)
    return settingsError(function, "no Sensitivities task");

  ordered_json settings;
  try
  {
    settings = ordered_json::parse(json);
  }
  catch (const std::exception& e)
  {
    return settingsError(function, std::string("invalid JSON: ") + e.what());
  }
  if (!settings.is_object())
    return settingsError(function, "settings must be a JSON object");

  // validate everything first, so that a failed call changes nothing

  for (const char* key : { "update_model", "scheduled" })
    if (settings.contains(key) && !settings[key].is_boolean())
      return settingsError(function, std::string(key) + " must be true or false");

  if (settings.contains("method") && !settings["method"].is_object())
    return settingsError(function, "method must be a JSON object");
  CTaskEnum::Method methodType;
  {
    std::string error;
    if (!checkMethodName(*task, settings, methodType, error))
      return settingsError(function, error);
  }

  auto subtask = problem->getOldSubTaskType();
  if (settings.contains("sub_task"))
  {
    if (!settings["sub_task"].is_string() || !sensSubtaskFromName(settings["sub_task"].get<std::string>(), subtask))
      return settingsError(function, settings["sub_task"].dump() + " is not a valid sub_task (Evaluation, Steady State, Time Series, Parameter Estimation, Optimization, Cross Section)");
  }

  auto subtaskTask = sensSubtaskTask(subtask);
  std::optional<CSensItem> effect, cause, secondaryCause;
  for (const std::string key : { "effect", "cause", "secondary_cause" })
  {
    if (!settings.contains(key))
      continue;
    CSensItem item;
    std::string error;
    if (!sensItemFromName(settings[key], item, error))
      return settingsError(function, error);

    bool isEffect = key == "effect";
    if (isEffect && !item.isSingleObject() && item.getListType() == CObjectLists::EMPTY_LIST)
      return settingsError(function, "the effect must be set");
    auto allowed = isEffect ? CSensProblem::getPossibleTargetFunctions(subtaskTask) : CSensProblem::getPossibleVariables(subtaskTask);
    if (!sensListAllowed(item, allowed))
      return settingsError(function, "'" + settings[key].get<std::string>() + "' is not available as " + key + " for the sub_task " + sensSubtaskName(subtask));

    if (isEffect)
      effect = item;
    else if (key == "cause")
      cause = item;
    else
      secondaryCause = item;
  }

  // apply

  if (settings.contains("update_model"))
    task->setUpdateModel(settings["update_model"].get<bool>());
  if (settings.contains("scheduled"))
    task->setScheduled(settings["scheduled"].get<bool>());
  if (settings.contains("method"))
  {
    if (methodType != CTaskEnum::Method::UnsetMethod)
      task->setMethodType(methodType);
    setGroupFromJson(task->getMethod(), settings["method"]);
  }
  if (settings.contains("sub_task"))
    problem->setOldSubTaskType(subtask);
  if (effect)
    problem->setTargetFunctions(*effect);

  // the causes are the problem's variables 0 and 1; an empty secondary cause
  // removes the second variable
  auto setVariable = [problem](size_t index, const CSensItem& item) {
    while (problem->getNumberOfVariables() < index)
      problem->addVariables(CSensItem(CObjectLists::EMPTY_LIST));
    problem->changeVariables(index, item);
  };
  if (cause)
    setVariable(0, *cause);
  if (secondaryCause)
  {
    if (secondaryCause->isSingleObject() || secondaryCause->getListType() != CObjectLists::EMPTY_LIST)
      setVariable(1, *secondaryCause);
    else
      while (problem->getNumberOfVariables() > 1)
        problem->removeVariables(problem->getNumberOfVariables() - 1);
  }

  return true;
}

std::string getSensitivityOptions(const std::string& subTask)
{
  CSensProblem* problem = nullptr;
  auto* task = getSensTask(&problem);
  if (task == nullptr || problem == nullptr)
  {
    settingsError("getSensitivityOptions", "no Sensitivities task");
    return "{}";
  }

  auto subtask = problem->getOldSubTaskType();
  if (!subTask.empty() && !sensSubtaskFromName(subTask, subtask))
  {
    settingsError("getSensitivityOptions", "'" + subTask + "' is not a valid sub_task (Evaluation, Steady State, Time Series, Parameter Estimation, Optimization, Cross Section)");
    return "{}";
  }

  auto names = [](const std::vector<CObjectLists::ListType>& types) {
    ordered_json list = ordered_json::array();
    for (auto type : types)
      list.push_back(CObjectLists::ListTypeName[type]);
    return list;
  };

  ordered_json result;
  result["sub_task"] = sensSubtaskName(subtask);
  result["sub_tasks"] = ordered_json::array();
  for (const auto& entry : kSensSubtaskNames)
    result["sub_tasks"].push_back(entry.second);
  auto subtaskTask = sensSubtaskTask(subtask);
  result["effects"] = names(CSensProblem::getPossibleTargetFunctions(subtaskTask));
  result["causes"] = names(CSensProblem::getPossibleVariables(subtaskTask));
  return result.dump(mIndent);
}

bool runSensitivities(bool useInitialValues)
{
  auto* task = getSensTask();
  if (task == nullptr)
  {
    mSensitivitiesError = "no Sensitivities task";
    return false;
  }

  CCopasiMessage::clearDeque();
  bool success = false;
  try
  {
    success = task->initialize(CCopasiTask::OUTPUT_UI, pDataModel, nullptr)
      && task->process(useInitialValues);
  }
  catch (...)
  {
    success = false;
  }

  try
  {
    task->restore(success);
  }
  catch (...)
  {
  }

  if (!success)
  {
    mSensitivitiesError = keptMessages();
    if (mSensitivitiesError.empty())
      mSensitivitiesError = "The sensitivities could not be calculated.";
    return false;
  }

  mSensitivitiesError.clear();
  return true;
}

// An annotated array of any dimensionality: one entry per dimension with
// COPASI's description and the element names, and the values nested once per
// dimension (a number for none).
static ordered_json convertDataArrayN(const CDataArray* pArray)
{
  ordered_json result;
  result["dimensions"] = ordered_json::array();
  result["values"] = nullptr;
  if (pArray == nullptr || pArray->getArray() == nullptr)
    return result;

  const auto* array = pArray->getArray();
  size_t dims = pArray->dimensionality();
  auto sizes = array->size();

  for (size_t d = 0; d < dims; ++d)
  {
    ordered_json dimension;
    dimension["description"] = pArray->getDimensionDescription(d);
    dimension["names"] = pArray->getAnnotationsString(d);
    result["dimensions"].push_back(dimension);
  }

  CArrayInterface::index_type index(dims, 0);
  std::function<ordered_json(size_t)> build = [&](size_t d) -> ordered_json {
    if (d == dims)
      return (*array)[index];
    ordered_json values = ordered_json::array();
    for (size_t i = 0; i < sizes[d]; ++i)
    {
      index[d] = i;
      values.push_back(build(d + 1));
    }
    return values;
  };
  result["values"] = build(0);
  return result;
}

std::string getSensitivityResults()
{
  ordered_json result;
  CSensProblem* problem = nullptr;
  auto* task = getSensTask(&problem);

  if (!mSensitivitiesError.empty() || task == nullptr || problem == nullptr)
  {
    result["status"] = "error";
    result["messages"] = mSensitivitiesError.empty() ? std::string("no Sensitivities task") : mSensitivitiesError;
    return result.dump(mIndent);
  }

  result["status"] = "success";
  result["scaled"] = convertDataArrayN(problem->getScaledResultAnnotated());
  result["unscaled"] = convertDataArrayN(problem->getResultAnnotated());
  if (problem->collapsRequested())
    result["summarized"] = convertDataArrayN(problem->getCollapsedResultAnnotated());
  return result.dump(mIndent);
}

// ---------------------------------------------------------------------------
// Parameter scan task
//
// The settings JSON uses the keys of COPASI's Python package basico, so that
// scripts translate directly. Items are nested: the first item is the outer
// loop, and the subtask runs at every point of the innermost one.

static const std::vector<std::pair<CScanProblem::Type, std::string>> kScanTypeNames = {
  { CScanProblem::SCAN_LINEAR, "scan" },
  { CScanProblem::SCAN_REPEAT, "repeat" },
  { CScanProblem::SCAN_RANDOM, "random" },
  { CScanProblem::SCAN_PARAMETER_SET, "parameter_set" },
};

// index = COPASI's "Distribution type"
static const std::vector<std::string> kScanDistributionNames = { "uniform", "normal", "poisson", "gamma" };

static bool scanTypeFromName(const std::string& name, CScanProblem::Type& type)
{
  for (const auto& entry : kScanTypeNames)
    if (entry.second == name)
    {
      type = entry.first;
      return true;
    }
  return false;
}

// The values of a "scan" item as COPASI stores them: numbers separated by
// any of ",; |" or white space.
static bool parseScanValues(const std::string& text, std::vector<double>& values)
{
  values.clear();
  size_t pos = 0;
  while (pos < text.size())
  {
    size_t end = text.find_first_of(",; |\n\t\r", pos);
    if (end == std::string::npos)
      end = text.size();
    if (end > pos)
    {
      std::string token = text.substr(pos, end - pos);
      char* parsedEnd = nullptr;
      double value = std::strtod(token.c_str(), &parsedEnd);
      if (parsedEnd == nullptr || parsedEnd == token.c_str() || *parsedEnd != '\0')
        return false;
      values.push_back(value);
    }
    pos = end + 1;
  }
  return true;
}

static std::string formatScanValues(const std::vector<double>& values)
{
  std::ostringstream str;
  str.precision(std::numeric_limits<double>::max_digits10);
  for (size_t i = 0; i < values.size(); ++i)
    str << (i > 0 ? " " : "") << values[i];
  return str.str();
}

static ordered_json scanItemToJson(const CCopasiParameterGroup& item)
{
  ordered_json entry;

  auto uintValue = [&item](const char* name, unsigned C_INT32 fallback) {
    const auto* p = item.getParameter(name);
    return p != nullptr && p->getType() == CCopasiParameter::Type::UINT ? p->getValue<unsigned C_INT32>() : fallback;
  };
  auto has = [&item](const char* name, CCopasiParameter::Type type) {
    const auto* p = item.getParameter(name);
    return p != nullptr && p->getType() == type;
  };

  auto type = static_cast<CScanProblem::Type>(uintValue("Type", CScanProblem::SCAN_LINEAR));
  std::string typeName;
  for (const auto& e : kScanTypeNames)
    if (e.first == type)
      typeName = e.second;
  if (typeName.empty())
    return entry; // break items: only meaningful for COPASI's reports and plots

  entry["type"] = typeName;
  entry["num_steps"] = uintValue("Number of steps", 0);

  if (type == CScanProblem::SCAN_LINEAR || type == CScanProblem::SCAN_RANDOM)
  {
    if (has("log", CCopasiParameter::Type::BOOL))
      entry["log"] = item.getValue<bool>("log");
    if (has("Minimum", CCopasiParameter::Type::DOUBLE))
      entry["min"] = item.getValue<C_FLOAT64>("Minimum");
    if (has("Maximum", CCopasiParameter::Type::DOUBLE))
      entry["max"] = item.getValue<C_FLOAT64>("Maximum");
  }

  if (type == CScanProblem::SCAN_RANDOM)
  {
    auto index = uintValue("Distribution type", 0);
    entry["distribution"] = index < kScanDistributionNames.size() ? kScanDistributionNames[index] : kScanDistributionNames[0];
  }
  else if (type == CScanProblem::SCAN_LINEAR)
  {
    std::vector<double> values;
    if (has("Values", CCopasiParameter::Type::STRING))
      parseScanValues(item.getValue<std::string>("Values"), values);
    entry["values"] = values;
    entry["use_values"] = has("Use Values", CCopasiParameter::Type::BOOL) && item.getValue<bool>("Use Values");
  }
  else if (type == CScanProblem::SCAN_PARAMETER_SET)
  {
    ordered_json names = ordered_json::array();
    const auto* group = dynamic_cast<const CCopasiParameterGroup*>(item.getParameter("ParameterSet CNs"));
    for (size_t i = 0; group != nullptr && i < group->size(); ++i)
    {
      const auto* p = group->getParameter(i);
      if (p == nullptr || p->getType() != CCopasiParameter::Type::CN)
        continue;
      const auto* set = dynamic_cast<const CModelParameterSet*>(pDataModel->getObject(CCommonName(p->getValue<CRegisteredCommonName>())));
      if (set != nullptr)
        names.push_back(set->getObjectName());
    }
    entry["parameter_sets"] = names;
  }

  if (type != CScanProblem::SCAN_PARAMETER_SET && has("Object", CCopasiParameter::Type::CN))
  {
    std::string cn = item.getValue<CRegisteredCommonName>("Object");
    if (!cn.empty())
    {
      const auto* obj = dynamic_cast<const CDataObject*>(pDataModel->getObject(CCommonName(cn)));
      if (obj != nullptr)
        entry["item"] = obj->getObjectDisplayName();
      entry["cn"] = cn;
    }
  }

  return entry;
}

static CScanProblem* getScanProblem(CScanTask** ppTask = nullptr)
{
  auto* task = getTaskPtr<CScanTask>("Scan");
  if (ppTask != nullptr)
    *ppTask = task;
  return task != nullptr ? dynamic_cast<CScanProblem*>(task->getProblem()) : nullptr;
}

static ordered_json scanItemsToJson(const CScanProblem& problem)
{
  ordered_json items = ordered_json::array();
  for (size_t i = 0; i < problem.getNumberOfScanItems(); ++i)
  {
    const auto* item = problem.getScanItem(i);
    if (item == nullptr)
      continue;
    auto entry = scanItemToJson(*item);
    if (!entry.empty())
      items.push_back(entry);
  }
  return items;
}

std::string getScanItems()
{
  auto* problem = getScanProblem();
  if (problem == nullptr)
    return "[]";
  return scanItemsToJson(*problem).dump(mIndent);
}

std::string getScanSettings()
{
  CScanTask* task = nullptr;
  auto* problem = getScanProblem(&task);
  if (problem == nullptr)
    return "{}";

  ordered_json settings;
  settings["update_model"] = task->isUpdateModel();
  settings["scheduled"] = task->isScheduled();
  settings["subtask"] = CTaskEnum::TaskName[problem->getSubtask()];
  settings["output_during_subtask"] = problem->getOutputInSubtask();

  auto flags = problem->getOutputSpecification();
  ordered_json spec = ordered_json::array();
  if (flags.isSet(CScanProblem::OutputType::subTaskBefore))
    spec.push_back("Before");
  if (flags.isSet(CScanProblem::OutputType::subTaskDuring))
    spec.push_back("During");
  if (flags.isSet(CScanProblem::OutputType::subTaskAfter))
    spec.push_back("After");
  settings["output_specification"] = spec;

  settings["continue_from_current_state"] = problem->getContinueFromCurrentState();
  settings["continue_on_error"] = problem->getContinueOnError();
  settings["scan_items"] = scanItemsToJson(*problem);
  return settings.dump(mIndent);
}

// A scan item checked against the model, ready to be added.
struct PreparedScanItem
{
  CScanProblem::Type type = CScanProblem::SCAN_LINEAR;
  unsigned C_INT32 steps = 0;
  const CDataObject* object = nullptr;
  ordered_json json;
  std::optional<std::string> values;
  std::vector<std::string> parameterSetCNs;
};

// The object a scan item changes: the display name in "item" (or "name")
// first, so that an edited name wins over a CN read with it, then the CN in
// "cn" (or "object_cn"). A model entity (e.g. "Values[k]") means its initial
// value.
static const CDataObject* scanItemObject(const ordered_json& item, std::string& error)
{
  for (const char* key : { "item", "name" })
  {
    if (!item.contains(key))
      continue;
    if (!item[key].is_string())
    {
      error = std::string(key) + " must be a string";
      return nullptr;
    }
    const auto* obj = pDataModel->findObjectByDisplayName(item[key].get<std::string>());
    if (obj == nullptr)
      continue;
    if (const auto* entity = dynamic_cast<const CModelEntity*>(obj))
      return entity->getInitialValueReference();
    if (obj->getObjectType() != "Reference")
      obj = obj->getValueObject();
    if (obj != nullptr)
      return obj;
  }

  for (const char* key : { "cn", "object_cn" })
  {
    if (!item.contains(key) || !item[key].is_string())
      continue;
    const auto* obj = dynamic_cast<const CDataObject*>(pDataModel->getObject(CCommonName(item[key].get<std::string>())));
    if (obj != nullptr && obj->getObjectName().find("[not found]") == std::string::npos)
      return obj;
  }

  error = "cannot resolve the object of scan item " + item.dump();
  return nullptr;
}

static bool prepareScanItem(const ordered_json& item, PreparedScanItem& prepared, std::string& error)
{
  if (!item.is_object())
  {
    error = "a scan item must be a JSON object";
    return false;
  }
  prepared.json = item;

  std::string typeName = item.contains("parameter_sets") ? "parameter_set" : "scan";
  if (item.contains("type"))
  {
    if (!item["type"].is_string())
    {
      error = "type must be a string";
      return false;
    }
    typeName = item["type"].get<std::string>();
  }
  if (!scanTypeFromName(typeName, prepared.type))
  {
    error = "unknown scan item type '" + typeName + "' (scan, repeat, random or parameter_set)";
    return false;
  }

  if (item.contains("num_steps"))
  {
    const auto& steps = item["num_steps"];
    if (!steps.is_number_integer() || steps.get<long long>() < 0)
    {
      error = "num_steps must be a non-negative integer";
      return false;
    }
    prepared.steps = static_cast<unsigned C_INT32>(steps.get<long long>());
  }

  for (const char* key : { "min", "max" })
    if (item.contains(key) && !item[key].is_number())
    {
      error = std::string(key) + " must be a number";
      return false;
    }
  for (const char* key : { "log", "use_values" })
    if (item.contains(key) && !item[key].is_boolean())
    {
      error = std::string(key) + " must be true or false";
      return false;
    }

  if (item.contains("distribution"))
  {
    if (!item["distribution"].is_string()
        || std::find(kScanDistributionNames.begin(), kScanDistributionNames.end(), item["distribution"].get<std::string>()) == kScanDistributionNames.end())
    {
      error = "distribution must be one of uniform, normal, poisson or gamma";
      return false;
    }
  }

  if (item.contains("values") && !item["values"].is_null())
  {
    std::vector<double> values;
    const auto& v = item["values"];
    if (v.is_string())
    {
      if (!parseScanValues(v.get<std::string>(), values))
      {
        error = "values must be numbers: " + v.get<std::string>();
        return false;
      }
    }
    else if (v.is_array())
    {
      for (const auto& number : v)
      {
        if (!number.is_number())
        {
          error = "values must be numbers";
          return false;
        }
        values.push_back(number.get<double>());
      }
    }
    else
    {
      error = "values must be an array of numbers or a string";
      return false;
    }
    // an empty list (as the getter writes when none are stored) changes
    // nothing
    if (!values.empty())
      prepared.values = formatScanValues(values);
  }

  if (prepared.type == CScanProblem::SCAN_LINEAR || prepared.type == CScanProblem::SCAN_RANDOM)
  {
    prepared.object = scanItemObject(item, error);
    if (prepared.object == nullptr)
      return false;
  }

  if (prepared.type == CScanProblem::SCAN_PARAMETER_SET)
  {
    if (!item.contains("parameter_sets") || !item["parameter_sets"].is_array())
    {
      error = "a parameter_set item needs parameter_sets, an array of parameter set names";
      return false;
    }
    for (const auto& name : item["parameter_sets"])
    {
      auto* set = name.is_string() ? getNamedParameterSet(pDataModel->getModel(), name.get<std::string>()) : nullptr;
      if (set == nullptr)
      {
        error = "no parameter set " + name.dump();
        return false;
      }
      prepared.parameterSetCNs.push_back(static_cast<const CDataObject*>(set)->getCN());
    }
    prepared.steps = static_cast<unsigned C_INT32>(prepared.parameterSetCNs.size());
  }

  return true;
}

static bool prepareScanItems(const ordered_json& items, std::vector<PreparedScanItem>& prepared, std::string& error)
{
  if (!items.is_array())
  {
    error = "scan_items must be an array";
    return false;
  }
  for (const auto& item : items)
  {
    PreparedScanItem p;
    if (!prepareScanItem(item, p, error))
      return false;
    prepared.push_back(std::move(p));
  }
  return true;
}

static void addPreparedScanItem(CScanProblem* problem, const PreparedScanItem& prepared)
{
  auto* group = problem->addScanItem(prepared.type, prepared.steps, prepared.object);
  const auto& item = prepared.json;

  auto exists = [group](const char* name) { return group->getParameter(name) != nullptr; };

  if (item.contains("min") && exists("Minimum"))
    group->setValue("Minimum", item["min"].get<C_FLOAT64>());
  if (item.contains("max") && exists("Maximum"))
    group->setValue("Maximum", item["max"].get<C_FLOAT64>());
  if (item.contains("log") && exists("log"))
    group->setValue("log", item["log"].get<bool>());

  if (prepared.values && exists("Values"))
  {
    group->setValue("Values", *prepared.values);
    group->setValue("Use Values", true);
  }
  if (item.contains("use_values") && exists("Use Values"))
    group->setValue("Use Values", item["use_values"].get<bool>());

  if (item.contains("distribution") && exists("Distribution type"))
  {
    auto it = std::find(kScanDistributionNames.begin(), kScanDistributionNames.end(), item["distribution"].get<std::string>());
    group->setValue("Distribution type", static_cast<unsigned C_INT32>(it - kScanDistributionNames.begin()));
  }

  if (prepared.type == CScanProblem::SCAN_PARAMETER_SET)
  {
    group->assertGroup("ParameterSet CNs");
    auto* sets = group->getGroup("ParameterSet CNs");
    sets->clear();
    for (size_t i = 0; i < prepared.parameterSetCNs.size(); ++i)
      sets->addParameter(std::to_string(i), CCopasiParameter::Type::CN, CRegisteredCommonName(prepared.parameterSetCNs[i]));
  }
}

// Converts output_specification (an array, or a string with '|' between
// entries) to COPASI's "Subtask Output" text. Entries are matched as basico
// does: any entry containing before, during or after (any case).
static bool scanOutputSpecification(const ordered_json& value, std::string& flags, std::string& error)
{
  std::vector<std::string> entries;
  if (value.is_string())
  {
    std::string text = value.get<std::string>();
    size_t pos = 0;
    while (pos <= text.size())
    {
      size_t end = text.find('|', pos);
      if (end == std::string::npos)
        end = text.size();
      if (end > pos)
        entries.push_back(text.substr(pos, end - pos));
      pos = end + 1;
    }
  }
  else if (value.is_array())
  {
    for (const auto& entry : value)
    {
      if (!entry.is_string())
      {
        error = "output_specification entries must be strings";
        return false;
      }
      entries.push_back(entry.get<std::string>());
    }
  }
  else
  {
    error = "output_specification must be an array of Before, During, After";
    return false;
  }

  bool before = false, during = false, after = false;
  for (auto entry : entries)
  {
    std::transform(entry.begin(), entry.end(), entry.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    bool known = false;
    if (entry.find("before") != std::string::npos)
      before = known = true;
    if (entry.find("during") != std::string::npos)
      during = known = true;
    if (entry.find("after") != std::string::npos)
      after = known = true;
    if (!known && entry != "none")
    {
      error = "unknown output_specification entry '" + entry + "' (Before, During or After)";
      return false;
    }
  }

  flags.clear();
  auto add = [&flags](const char* flag) { flags += (flags.empty() ? "" : "|") + std::string(flag); };
  if (before)
    add("subTaskBefore");
  if (during)
    add("subTaskDuring");
  if (after)
    add("subTaskAfter");
  return true;
}

// Shared by setScanSettings (settings object), setScanItems (array of items,
// replacing) and addScanItem (one item, appended). Checks everything before
// changing anything.
static bool applyScanSettings(const std::string& function, const std::string& jsonString, bool itemsOnly, bool append)
{
  ensureModel();
  CScanTask* task = nullptr;
  auto* problem = getScanProblem(&task);
  if (problem == nullptr)
    return settingsError(function, "no Scan task");

  ordered_json settings;
  try
  {
    settings = ordered_json::parse(jsonString);
  }
  catch (const std::exception& e)
  {
    return settingsError(function, std::string("invalid JSON: ") + e.what());
  }

  if (itemsOnly)
  {
    ordered_json wrapped;
    wrapped["scan_items"] = append ? ordered_json::array({ settings }) : settings;
    settings = wrapped;
  }

  if (!settings.is_object())
    return settingsError(function, "settings must be a JSON object");

  for (const char* key : { "update_model", "scheduled", "output_during_subtask", "continue_from_current_state", "continue_on_error" })
    if (settings.contains(key) && !settings[key].is_boolean())
      return settingsError(function, std::string(key) + " must be true or false");

  CTaskEnum::Task subtask = CTaskEnum::Task::UnsetTask;
  if (settings.contains("subtask"))
  {
    if (!settings["subtask"].is_string())
      return settingsError(function, "subtask must be a string");
    auto name = settings["subtask"].get<std::string>();
    subtask = CTaskEnum::TaskName.toEnum(name, CTaskEnum::Task::UnsetTask);
    // the subtasks COPASI's scan can run
    static const std::set<CTaskEnum::Task> allowed = {
      CTaskEnum::Task::steadyState, CTaskEnum::Task::timeCourse, CTaskEnum::Task::mca,
      CTaskEnum::Task::lyap, CTaskEnum::Task::optimization, CTaskEnum::Task::parameterFitting,
      CTaskEnum::Task::sens, CTaskEnum::Task::lna, CTaskEnum::Task::tssAnalysis,
      CTaskEnum::Task::crosssection, CTaskEnum::Task::timeSens };
    bool found = false;
    for (const auto& other : *pDataModel->getTaskList())
      found = found || other.getType() == subtask;
    if (allowed.count(subtask) == 0 || !found)
      return settingsError(function, "'" + name + "' is not a valid subtask");
  }

  // output_specification wins over COPASI's older flag
  std::optional<std::string> outputFlags;
  if (settings.contains("output_specification"))
  {
    std::string flags, error;
    if (!scanOutputSpecification(settings["output_specification"], flags, error))
      return settingsError(function, error);
    outputFlags = flags;
  }
  else if (settings.contains("output_during_subtask"))
    outputFlags = settings["output_during_subtask"].get<bool>() ? "subTaskDuring" : "";
  else if (subtask != CTaskEnum::Task::UnsetTask && subtask != problem->getSubtask())
  {
    // a new subtask gets COPASI's default: output during the subtask only for
    // the tasks that write output during their run, otherwise one row per run
    bool writesDuring = subtask == CTaskEnum::Task::timeCourse || subtask == CTaskEnum::Task::crosssection;
    outputFlags = writesDuring ? "subTaskDuring" : "";
  }

  std::vector<PreparedScanItem> items;
  bool hasItems = settings.contains("scan_items");
  if (hasItems)
  {
    std::string error;
    if (!prepareScanItems(settings["scan_items"], items, error))
      return settingsError(function, error);
  }

  if (settings.contains("update_model"))
    task->setUpdateModel(settings["update_model"].get<bool>());
  if (settings.contains("scheduled"))
    task->setScheduled(settings["scheduled"].get<bool>());
  if (subtask != CTaskEnum::Task::UnsetTask)
    problem->setSubtask(subtask);
  if (outputFlags)
    problem->setOutputSpecification(*outputFlags);
  if (settings.contains("continue_from_current_state"))
    problem->setContinueFromCurrentState(settings["continue_from_current_state"].get<bool>());
  if (settings.contains("continue_on_error"))
    problem->setContinueOnError(settings["continue_on_error"].get<bool>());

  if (hasItems)
  {
    if (!append)
      problem->clearScanItems();
    for (const auto& item : items)
      addPreparedScanItem(problem, item);
  }

  return true;
}

bool setScanSettings(const std::string& json)
{
  return applyScanSettings("setScanSettings", json, false, false);
}

bool setScanItems(const std::string& json)
{
  return applyScanSettings("setScanItems", json, true, false);
}

bool addScanItem(const std::string& json)
{
  return applyScanSettings("addScanItem", json, true, true);
}

// The CN to record for an output name, resolved as setSelectionList does:
// "Time", model element names and ids, CNs, display names, and the
// elasticity / control coefficient notation. Empty if nothing matches.
static std::string outputNameToCN(const std::string& item)
{
  auto* pModel = pDataModel->getModel();
  if (item == "Time" || item == "time")
    return pModel->getValueReference()->getCN();

  auto elementCN = [](CModelElement* el) -> std::string
    {
      if (el == nullptr)
        return {};
      const auto* obj = dynamic_cast<const CDataObject*>(pDataModel->getObject(el->cn));
      if (obj == nullptr)
        return {};
      if (obj->getObjectType() != "Reference")
        obj = obj->getValueObject();
      return obj != nullptr ? std::string(obj->getCN()) : std::string();
    };

  for (auto* el : { findElement(mFloatingSpecies, &mFloatingSpeciesIdMap, item),
                    findElement(mBoundarySpecies, &mBoundarySpeciesIdMap, item),
                    findElement(mCompartments, &mCompartmentsIdMap, item),
                    findElement(mReactions, &mReactionsIdMap, item),
                    findElement(mLocalParameters, nullptr, item),
                    findElement(mGlobalParameters, &mGlobalParametersIdMap, item) })
  {
    auto cn = elementCN(el);
    if (!cn.empty())
      return cn;
  }

  if (item.find("CN=") == 0)
  {
    const auto* obj = dynamic_cast<const CDataObject*>(pDataModel->getObject(CCommonName(item)));
    if (obj != nullptr && obj->getObjectName().find("[not found]") == std::string::npos)
      return obj->getCN();
  }

  const auto* obj = pDataModel->findObjectByDisplayName(item);
  if (obj != nullptr)
  {
    if (obj->getObjectType() == "Reference")
      return obj->getCN();
    if (const auto* pMetab = dynamic_cast<const CMetab*>(obj))
      return pMetab->getConcentrationReference()->getCN();
    if (const auto* pEntity = dynamic_cast<const CModelEntity*>(obj))
      return pEntity->getValueReference()->getCN();
  }

  if (const auto* ccObj = resolveMcaObject(item))
    return ccObj->getCN();

  return {};
}

// Records the scan's output as rows: every BEFORE, DURING and AFTER event
// becomes a row, in the order the tasks write them (COPASI's data handler
// keeps BEFORE and AFTER values in flat lists, which loses the rows), and
// every separator is remembered as the row index where a new block starts.
class ScanRecorder : public CDataHandler
{
public:
  std::vector<COutputInterface::Activity> activities;
  std::vector<size_t> separators;

  void output(const Activity& activity) override
  {
    if (activity != COutputInterface::BEFORE && activity != COutputInterface::DURING && activity != COutputInterface::AFTER)
      return;
    CDataHandler::output(COutputInterface::DURING);
    activities.push_back(activity);
  }

  void separate(const Activity&) override
  {
    separators.push_back(getDuringData().size());
  }

  void finish() override
  {
  }
};

std::string runScan(const std::string& outputJson)
{
  try
  {
    ensureModel();
    auto* task = getTaskPtr<CScanTask>("Scan");
    if (task == nullptr || pDataModel->getModel() == nullptr)
      return jsonError("no Scan task");

    std::vector<std::string> names;
    if (!outputJson.empty())
    {
      ordered_json output;
      try
      {
        output = ordered_json::parse(outputJson);
      }
      catch (const std::exception& e)
      {
        return jsonError(std::string("invalid JSON: ") + e.what());
      }
      if (!output.is_null() && !output.is_array())
        return jsonError("output must be an array of names");
      if (output.is_array())
        for (const auto& name : output)
        {
          if (!name.is_string())
            return jsonError("output must be an array of names");
          names.push_back(name.get<std::string>());
        }
    }
    if (names.empty())
      names = mSelectionList;
    if (names.empty())
      return jsonError("nothing to record: give output names or set a selection list");

    std::vector<std::string> cns;
    std::string unresolved;
    for (const auto& name : names)
    {
      auto cn = outputNameToCN(name);
      if (cn.empty())
        unresolved += (unresolved.empty() ? "" : ", ") + name;
      cns.push_back(cn);
    }
    if (!unresolved.empty())
      return jsonError("cannot resolve output: " + unresolved);

    CCopasiMessage::clearDeque();

    ScanRecorder recorder;
    for (const auto& cn : cns)
      recorder.addDuringName(CRegisteredCommonName(cn));

    bool success = false;
    {
      DataHandlerInterfaceGuard guard(pDataModel, &recorder);
      try
      {
        success = task->initialize(CCopasiTask::OUTPUT_UI, pDataModel, nullptr)
          && task->process(true);
      }
      catch (...)
      {
        success = false;
      }

      try
      {
        task->restore(success);
      }
      catch (...)
      {
      }
    }

    if (!success)
    {
      auto messages = keptMessages();
      return jsonError(messages.empty() ? "The scan failed." : messages);
    }

    // the scan's own BEFORE (first row) and AFTER (last row) are not results
    const auto& data = recorder.getDuringData();
    bool aligned = recorder.activities.size() == data.size();
    size_t first = 0;
    size_t last = data.size();
    if (aligned && last > first && recorder.activities.front() == COutputInterface::BEFORE)
      ++first;
    if (aligned && last > first && recorder.activities.back() == COutputInterface::AFTER)
      --last;

    std::vector<std::vector<double>> columns(cns.size());
    for (auto& column : columns)
      column.reserve(last - first);
    for (size_t row = first; row < last; ++row)
      for (size_t i = 0; i < cns.size(); ++i)
        columns[i].push_back(i < data[row].size() ? data[row][i] : std::numeric_limits<double>::quiet_NaN());

    std::vector<size_t> runStarts;
    if (last > first)
    {
      runStarts.push_back(0);
      for (auto separator : recorder.separators)
      {
        if (separator <= first)
          continue;
        size_t start = separator - first;
        if (start < last - first && start != runStarts.back())
          runStarts.push_back(start);
      }
    }

    ordered_json result;
    result["status"] = "success";
    result["num_variables"] = names.size();
    result["recorded_steps"] = last - first;
    result["titles"] = names;
    result["run_starts"] = runStarts;
    result["columns"] = columns;

    // e.g. "3 subtask executions failed." with continue_on_error
    auto messages = keptMessages();
    if (!messages.empty())
      result["messages"] = messages;

    return result.dump(mIndent);
  }
  catch (...)
  {
    auto messages = keptMessages();
    return jsonError(messages.empty() ? "The scan failed." : messages);
  }
}


// Converts an optimization bound to JSON: a number when the bound is a finite
// numeric literal, otherwise the original string ("-inf", "inf" or an object CN),
// so that the value can be passed back to setOptItemFromJson unchanged.
static ordered_json optBoundToJson(const CRegisteredCommonName& bound)
{
  const std::string text = bound;
  try
  {
    size_t consumed = 0;
    double value = std::stod(text, &consumed);
    if (consumed == text.size() && std::isfinite(value))
      return value;
  }
  catch (...)
  {
  }
  return text;
}

// Writes entry[key] (see optBoundToJson) and, when the bound references a
// model object, entry[key + "_name"] with that object's display name
// (e.g. "Values[k].InitialValue" or "[S]_0"), which displayNameToCN resolves
// back to the same CN.
static void addBoundToJson(ordered_json& entry, const std::string& key, const CRegisteredCommonName& bound)
{
  entry[key] = optBoundToJson(bound);

  if (pDataModel == nullptr || !isObjectBound(bound))
    return;

  const CDataObject* obj = dynamic_cast<const CDataObject*>(pDataModel->getObject(CCommonName(bound)));
  if (obj != nullptr)
    entry[key + "_name"] = obj->getObjectDisplayName();
}

static ordered_json getAffectedExperimentNames(const CFitItem* fitItem);
static ordered_json getAffectedValidationExperimentNames(const CFitItem* fitItem);

bool runOptimization(bool useInitialValues)
{
  ensureModel();
  if (pDataModel == nullptr || pDataModel->getModel() == nullptr)
    return false;

  pDataModel->getModel()->compileIfNecessary(nullptr);

  auto* task = getTaskPtr<COptTask>("Optimization");
  if (task == nullptr)
    return false;

  // a stale error in the message queue (e.g. from a failed setOptSettings)
  // would make initialize fail
  CCopasiMessage::clearDeque();

  if (!task->initialize(CCopasiTask::OUTPUT_UI, pDataModel, nullptr))
    return false;

  if (!task->process(useInitialValues))
    return false;

  if (!task->restore(true))
    return false;

  return true;
}

void addItemsToArray(ordered_json& result, const std::vector<COptItem*>& items, bool includeStart)
{
  for (const auto* item : items)
  {
    if (item == NULL)
      continue;

    const CDataObject* obj = dynamic_cast<const CDataObject*>(
      pDataModel->getObject(CCommonName(item->getObjectCN())));
    if (obj == NULL)
      continue;

    const CDataObject* parent = obj->getObjectParent();
    std::string name = parent != NULL ? parent->getObjectDisplayName() : obj->getObjectDisplayName();

    ordered_json entry;
    addBoundToJson(entry, "lower", item->getLowerBound());
    addBoundToJson(entry, "upper", item->getUpperBound());
    if (includeStart)
      entry["start"] = item->getStartValue();
    entry["name"] = name;
    entry["object_cn"] = item->getObjectCN();

    auto* fitItem = dynamic_cast<const CFitItem*>(item);
    if (fitItem != NULL)
    {
      entry["affected"] = getAffectedExperimentNames(fitItem);
      entry["affected_validation"] = getAffectedValidationExperimentNames(fitItem);
    }

    result.push_back(entry);
  }
}

std::string getOptItems()
{
  auto* problem = getOptProblem();

  ordered_json result = ordered_json::array();

  if (problem == nullptr)
    return result.dump(mIndent);

  const auto& items = problem->getOptItemList(false);
  addItemsToArray(result, items);

  return result.dump(mIndent);
}

// The CN of an optimization item or constraint: "object_cn", or the CN of
// "name" (a display name). Empty if neither gives one.
static std::string optItemCN(const ordered_json& jsonItem)
{
  std::string cn;
  if (jsonItem.is_object() && jsonItem.contains("object_cn") && jsonItem["object_cn"].is_string())
    cn = jsonItem["object_cn"].get<std::string>();
  if (cn.empty() && jsonItem.is_object() && jsonItem.contains("name") && jsonItem["name"].is_string())
    cn = displayNameToCN(jsonItem["name"].get<std::string>());
  return cn;
}

// Replaces the items (or constraints) of the problem with jsonItems.
static bool replaceOptItems(COptProblem* problem, const ordered_json& jsonItems, bool constraints)
{
  if (constraints)
    while (problem->getConstraintList().size() > 0)
      problem->removeOptConstraint(0);
  else
    while (problem->getOptItemSize() > 0)
      problem->removeOptItem(0);

  bool ok = true;
  for (auto jsonItem : jsonItems)
  {
    auto cn = optItemCN(jsonItem);
    if (cn.empty())
    {
      ok = false;
      continue;
    }

    auto& item = constraints
      ? problem->addOptConstraint(CRegisteredCommonName(cn))
      : problem->addOptItem(CRegisteredCommonName(cn));
    ok = setOptItemFromJson(&item, jsonItem) && ok;
  }

  return ok;
}

bool setOptItems(const std::string& jsonString)
{
  // parse the JSON and set the fit items accordingly
  auto* problem = getOptProblem();
  if (!problem)
    return false;

  ordered_json jsonItems;
  try
  {
    jsonItems = ordered_json::parse(jsonString);
  }
  catch (const std::exception& e)
  {
    return false;
  }

  return replaceOptItems(problem, jsonItems, false);
}

std::string getOptConstraints()
{
  auto* problem = getOptProblem();

  ordered_json result = ordered_json::array();

  if (problem == nullptr)
    return result.dump(mIndent);

  const auto& items = problem->getConstraintList();
  addItemsToArray(result, items, false);

  return result.dump(mIndent);
}

bool setOptConstraints(const std::string& jsonString)
{
  // parse the JSON and set the fit items accordingly
  auto* problem = getOptProblem();
  if (!problem)
    return false;

  ordered_json jsonItems;
  try
  {
    jsonItems = ordered_json::parse(jsonString);
  }
  catch (const std::exception& e)
  {
    return false;
  }

  return replaceOptItems(problem, jsonItems, true);
}

std::string getOptSolution()
{
  auto* problem = getOptProblem();

  ordered_json result = ordered_json::array();

  if (problem == nullptr)
    return result.dump(mIndent);

  const auto& solution = problem->getSolutionVariables(false);
  const auto& grad = problem->getVariableGradients();

  const auto& items = problem->getOptItemList(false);

  if (solution.size() != items.size())
    return result.dump(mIndent);

  for (size_t i = 0; i < solution.size(); ++i)
  {
    auto* item = items[i];
    if (item == NULL)
      continue;

    const CDataObject* obj = dynamic_cast<const CDataObject*>(
      pDataModel->getObject(CCommonName(item->getObjectCN())));
    if (obj == NULL)
      continue;

    const CDataObject* parent = obj->getObjectParent();
    std::string name = parent != NULL ? parent->getObjectDisplayName() : obj->getObjectDisplayName();

    ordered_json entry;
    entry["name"] = name;
    addBoundToJson(entry, "lower", item->getLowerBound());
    addBoundToJson(entry, "upper", item->getUpperBound());
    entry["start"] = item->getLastStartValue();
    entry["sol"] = solution[i];
    entry["gradient"] = grad.size() > i ? grad[i] : std::numeric_limits<double>::quiet_NaN();
    result.push_back(entry);
  }

  return result.dump(mIndent);
}

std::string getOptStatistic()
{
  auto* problem = getOptProblem();

  ordered_json result;

  if (problem == nullptr)
    return result.dump(mIndent);

  result["obj"] = problem->getSolutionValue();
  unsigned C_INT32 f_evals = problem->getFunctionEvaluations();
  double cpu_time = problem->getExecutionTime();
  result["f_evals"] = f_evals;
  result["failed_evals_exception"] = problem->getFailedEvaluationsExc();
  result["failed_evals_nan"] = problem->getFailedEvaluationsNaN();
  result["constraint_evals"] = problem->getConstraintEvaluations();
  result["failed_constraint_evals"] = problem->geFailedConstraintCounter();
  result["cpu_time"] = cpu_time;

  if (f_evals == 0 || cpu_time == 0.0)
    result["evals_per_sec"] = 0.0;
  else
    result["evals_per_sec"] = f_evals / cpu_time;

  return result.dump(mIndent);
}

// Translates count experiment keys, returned by keyAt(index), into experiment names.
template <typename KeyAt>
static ordered_json experimentKeysToNames(size_t count, KeyAt keyAt)
{
  ordered_json names = ordered_json::array();

  auto* keyFactory = CRootContainer::getKeyFactory();
  if (keyFactory == NULL)
    return names;

  for (size_t j = 0; j < count; ++j)
  {
    auto* obj = keyFactory->get(keyAt(j));
    if (obj != NULL)
      names.push_back(obj->getObjectName());
  }
  return names;
}

static ordered_json getAffectedExperimentNames(const CFitItem* fitItem)
{
  if (fitItem == NULL)
    return ordered_json::array();

  return experimentKeysToNames(fitItem->getExperimentCount(),
    [fitItem](size_t j) { return fitItem->getExperiment(j); });
}

static ordered_json getAffectedValidationExperimentNames(const CFitItem* fitItem)
{
  if (fitItem == NULL)
    return ordered_json::array();

  return experimentKeysToNames(fitItem->getCrossValidationCount(),
    [fitItem](size_t j) { return fitItem->getCrossValidation(j); });
}

bool runParameterEstimation(bool useInitialValues)
{
  ensureModel();
  if (pDataModel == nullptr || pDataModel->getModel() == nullptr)
    return false;

  pDataModel->getModel()->compileIfNecessary(nullptr);

  auto* task = getTaskPtr<CFitTask>("Parameter Estimation");
  auto* problem = task ? dynamic_cast<CFitProblem*>(task->getProblem()) : nullptr;

  // the fit refuses to initialize while any error is queued, also one left
  // by an earlier, unrelated call (e.g. reading experiment data)
  CCopasiMessage::clearDeque();
  if (!task->initialize(CCopasiTask::OUTPUT_UI, pDataModel, nullptr))
    return false;

  if (!task->process(useInitialValues))
    return false;

  if (!task->restore(true))
    return false;

  return true;
}

std::string getFitSolution()
{
  auto* problem = getFitProblem();

  ordered_json result = ordered_json::array();

  if (problem == nullptr)
    return result.dump(mIndent);

  const auto& solution = problem->getSolutionVariables(false);
  const auto& gradients = problem->getVariableGradients();
  const auto& stddev = problem->getVariableStdDeviations();
  const auto& items = problem->getOptItemList(false);

  if (solution.size() != items.size())
    return result.dump(mIndent);

  for (size_t i = 0; i < solution.size(); ++i)
  {
    auto* item = items[i];
    if (item == NULL)
      continue;

    const CDataObject* obj = dynamic_cast<const CDataObject*>(
      pDataModel->getObject(CCommonName(item->getObjectCN())));
    if (obj == NULL)
      continue;

    const CDataObject* parent = obj->getObjectParent();
    std::string name = parent != NULL ? parent->getObjectDisplayName() : obj->getObjectDisplayName();

    ordered_json entry;
    entry["name"] = name;
    addBoundToJson(entry, "lower", item->getLowerBound());
    addBoundToJson(entry, "upper", item->getUpperBound());
    entry["sol"] = solution[i];
    entry["start"] = item->getLastStartValue();
    entry["affected"] = getAffectedExperimentNames(dynamic_cast<CFitItem*>(item));
    entry["affected_validation"] = getAffectedValidationExperimentNames(dynamic_cast<CFitItem*>(item));
    entry["gradient"] = gradients.size() > i ? gradients[i] : std::numeric_limits < double>::quiet_NaN();
    entry["stddev"] = stddev.size() > i ? stddev[i] : std::numeric_limits < double>::quiet_NaN();
    result.push_back(entry);
  }

  return result.dump(mIndent);
}

std::string getFim()
{
  auto* problem = getFitProblem();

  ordered_json result;

  if (problem == nullptr)
    return result.dump(mIndent);

  result["fim"] = convertDataArray(&problem->getFisherInformation()); 
  result["fim_eigenvalues"] = convertDataArray(&problem->getFisherInformationEigenvalues());
  result["fim_eigenvectors"] = convertDataArray(&problem->getFisherInformationEigenvectors());

  result["scaled_fim"] = convertDataArray(&problem->getScaledFisherInformation());
  result["scaled_fim_eigenvalues"] = convertDataArray(&problem->getScaledFisherInformationEigenvalues());
  result["scaled_fim_eigenvectors"] = convertDataArray(&problem->getScaledFisherInformationEigenvectors());

  return result.dump(mIndent);
}

std::string getFitItems()
{
  auto* problem = getFitProblem();

  ordered_json result = ordered_json::array();

  if (problem == nullptr)
    return result.dump(mIndent);

  const auto& items = problem->getOptItemList(false);
  addItemsToArray(result, items);

  return result.dump(mIndent);
}

bool setFitItems(const std::string& jsonString)
{
  // parse the JSON and set the fit items accordingly
  auto* problem = getFitProblem();
  if (!problem)
    return false;

  ordered_json jsonItems;
  try
  {
    jsonItems = ordered_json::parse(jsonString);
  }
  catch (const std::exception& e)
  {
    return false;
  }

  // remove existing
  while (problem->getOptItemSize() > 0)
    problem->removeOptItem(0);

  bool ok = true;
  for (auto& jsonItem : jsonItems)
  {
    // if object_cn is not present, resolve the display name to a common name
    auto cn = jsonItem.value("object_cn", "");
    if (cn.empty() && jsonItem.contains("name") && jsonItem["name"].is_string())
      cn = displayNameToCN(jsonItem["name"].get<std::string>());

    if (cn.empty())
    {
      ok = false;
      continue;
    }

    auto& item = problem->addFitItem(CRegisteredCommonName(cn));
    ok = setOptItemFromJson(&item, jsonItem) && ok;
  }

  return ok;
}

std::string getFitConstraints()
{
  auto* problem = getFitProblem();

  ordered_json result = ordered_json::array();

  if (problem == nullptr)
    return result.dump(mIndent);

  const auto& items = problem->getConstraintList();
  addItemsToArray(result, items, false);

  return result.dump(mIndent);
}

bool setFitConstraints(const std::string& jsonString)
{
  // parse the JSON and set the fit items accordingly
  auto* problem = getFitProblem();
  if (!problem)
    return false;

  ordered_json jsonItems;
  try
  {
    jsonItems = ordered_json::parse(jsonString);
  }
  catch (const std::exception& e)
  {
    return false;
  }

  // remove existing
  while (problem->getConstraintList().size() > 0)
    problem->removeOptConstraint(0);

  bool ok = true;
  for (auto& jsonItem : jsonItems)
  {
    // if object_cn is not present, resolve the display name to a common name
    auto cn = jsonItem.value("object_cn", "");
    if (cn.empty() && jsonItem.contains("name") && jsonItem["name"].is_string())
      cn = displayNameToCN(jsonItem["name"].get<std::string>());

    if (cn.empty())
    {
      ok = false;
      continue;
    }

    auto& item = problem->addFitConstraint(CRegisteredCommonName(cn));
    ok = setOptItemFromJson(&item, jsonItem) && ok;
  }

  return ok;
}

std::string getFitStatistic()
{
  auto* problem = getFitProblem();

  ordered_json result;

  if (problem == nullptr)
    return result.dump(mIndent);

  auto& experiments = problem->getExperimentSet();
  unsigned C_INT32 f_evals = problem->getFunctionEvaluations();
  double cpu_time = problem->getExecutionTime();

  result["obj"] = problem->getSolutionValue();
  result["rms"] = problem->getRMS();
  result["sd"] = problem->getStdDeviation();
  result["f_evals"] = f_evals;
  result["failed_evals_exception"] = problem->getFailedEvaluationsExc();
  result["failed_evals_nan"] = problem->getFailedEvaluationsNaN();
  result["constraint_evals"] = problem->getConstraintEvaluations();
  result["failed_constraint_evals"] = problem->geFailedConstraintCounter();
  result["cpu_time"] = cpu_time;
  result["data_points"] = experiments.getDataPointCount();
  result["valid_data_points"] = experiments.getValidValueCount();

  if (f_evals == 0 || cpu_time == 0.0)
    result["evals_per_sec"] = 0.0;
  else
    result["evals_per_sec"] = f_evals / cpu_time;

  return result.dump(mIndent);
}

std::string getCorrelationMatrix()
{
  auto* problem = getFitProblem();

  ordered_json result;

  if (problem == nullptr)
    return result.dump(mIndent);

  return convertDataArray(&problem->getCorrelations()).dump(mIndent);
}

std::string getSimulationResults()
{
  auto* task = getTaskPtr<CTrajectoryTask>("Time-Course");
  if (task == nullptr)
  {
    ordered_json j;
    j["status"] = "success";
    j["num_variables"] = 0;
    j["recorded_steps"] = 0;
    j["titles"] = std::vector<std::string>{};
    j["columns"] = std::vector<std::vector<double>>{};
    return j.dump(mIndent);
  }

  return convertTimeSeriesToJSON(task->getTimeSeries()).dump(mIndent);
}

namespace
{
// Index of the time in the math container's initial state, which is the state
// a time course starts from. With "update model" (the default) it is the end
// state of the previous run, i.e. the model's current state.
size_t initialStateTimeIndex(const CMathContainer& container)
{
  return container.getCountFixed() + container.getCountFixedEventTargets();
}

void setInitialStateTime(double time)
{
  auto& container = pDataModel->getModel()->getMathContainer();
  container.getInitialState()[initialStateTimeIndex(container)] = time;
  // push to the model too, so that a recompile during initialize keeps it
  container.pushInitialState();
}

// Labels the current state with startTime for the duration of one run and
// puts the model's previous initial time back afterwards, however the run
// ends. CCopasiTask::restore sets the initial time to 0 (autonomous models)
// or to the end time (time-dependent models); restoring the previous value
// keeps simulate() and reset() starting at the model's own initial time.
// The model's current time stays at the end time of the run.
class InitialTimeLabel
{
public:
  explicit InitialTimeLabel(double startTime)
  {
    auto* pModel = pDataModel->getModel();
    pModel->compileIfNecessary(nullptr);
    auto& container = pModel->getMathContainer();
    mPrevious = container.getInitialState()[initialStateTimeIndex(container)];
    setInitialStateTime(startTime);
  }

  ~InitialTimeLabel()
  {
    try
    {
      setInitialStateTime(mPrevious);
    }
    catch (...)
    {
    }
  }

private:
  double mPrevious = 0;
};

// Runs the time course with the settings in yaml. With pStartTime the run
// continues from the current state labelled as *pStartTime (agreed
// simulation API semantics); without it the run starts at the model's initial
// time. Returns an empty string on success, otherwise the error messages.
std::string runTimeCourse(ordered_json& yaml, const double* pStartTime, CTrajectoryTask*& task)
{
  invalidateSimulationMatrix();
  ensureModel();

  CCopasiMessage::clearDeque();

  task = getTaskPtr<CTrajectoryTask>("Time-Course");
  if (task == nullptr)
    return "Time-Course task not available.";

  if (mAutoUpdateModel)
    task->setUpdateModel(true);

  auto* problem = dynamic_cast<CTrajectoryProblem*>(task->getProblem());

  applyYaml(yaml);
  if (problem != nullptr)
    problem->setTimeSeriesRequested(true);

  size_t pos = CCopasiMessage::size();

  setSelectionList(mSelectionList);

  DataHandlerInterfaceGuard handlerGuard(pDataModel, mpDataHandler);

  std::unique_ptr<InitialTimeLabel> label;
  if (pStartTime != nullptr)
    label = std::make_unique<InitialTimeLabel>(*pStartTime);

  if (!task->initialize(CCopasiTask::OUTPUT_UI, pDataModel, nullptr))
    return keptMessages(pos, "No Output");

  if (!task->process(true))
    return keptMessages(pos, "No Output");

  if (!task->restore())
    return keptMessages(pos, "No Output");

  mSimulationRecorded = true;
  return {};
}

std::string simulateLabelledJSON(ordered_json& yaml, bool includeData, const double* pStartTime)
{
  try
  {
    CTrajectoryTask* task = nullptr;
    auto error = runTimeCourse(yaml, pStartTime, task);
    if (!error.empty())
      return jsonError(error);

    if (mpDataHandler)
      return convertDataHandlerToJSON(*mpDataHandler, includeData).dump(mIndent);

    return convertTimeSeriesToJSON(task->getTimeSeries(), includeData).dump(mIndent);
  }
  catch (CCopasiException& e)
  {
    return jsonError(keptMessages(0, "No Output"));
  }
  catch (std::exception& e)
  {
    return jsonError(e.what());
  }
}
}

std::string simulateJSON(ordered_json& yaml, bool includeData)
{
  return simulateLabelledJSON(yaml, includeData, nullptr);
}

std::string getTimeCourseSettings()
{
  ordered_json yaml;
  auto* task = getTaskPtr<CTrajectoryTask>("Time-Course");
  if (task == nullptr)
    return yaml.dump(mIndent);

  auto* problem = dynamic_cast<CTrajectoryProblem*>(task->getProblem());
  if (problem != nullptr)
    yaml["problem"] = convertGroupToJson(problem);

  auto* method = task->getMethod();
  if (method != nullptr)
  {
    yaml["method"] = convertGroupToJson(method);
    yaml["method"]["name"] = method->getObjectName();
  }
  return yaml.dump(mIndent);
}

std::string getOptSettings()
{
  auto* task = getTaskPtr<COptTask>("Optimization");
  auto* problem = task ? dynamic_cast<COptProblem*>(task->getProblem()) : nullptr;
  if (!task || !problem)
    return "";

  ordered_json yaml;

  yaml["update_model"] = task->isUpdateModel();
  yaml["scheduled"] = task->isScheduled();

  yaml["problem"] = convertGroupToJson(problem);

  auto* method = task->getMethod();
  if (method != nullptr)
  {
    yaml["method"] = convertGroupToJson(method);
    yaml["method"]["name"] = method->getObjectName();
  }

  // exact display names, so that setOptSettings reads the same objective back
  yaml["objective"] = cnInfixToExactDisplay(problem->getObjectiveFunction());
  yaml["subtask"] = CTaskEnum::TaskName[problem->getSubtaskType()];
  yaml["maximize"] = problem->maximize();

  auto& optItems = problem->getOptItemList(false);
  ordered_json items = ordered_json::array();
  addItemsToArray(items, optItems);
  yaml["items"] = items;

  auto& optConstraints = problem->getConstraintList();
  ordered_json constraints = ordered_json::array();
  addItemsToArray(constraints, optConstraints);
  yaml["constraints"] = constraints;

  return yaml.dump(mIndent);
}

static bool optSettingsError(const std::string& error)
{
  return settingsError("setOptSettings", error);
}

bool setOptSettings(const std::string& jsonString)
{
  ensureModel();
  auto* task = getTaskPtr<COptTask>("Optimization");
  auto* problem = task ? dynamic_cast<COptProblem*>(task->getProblem()) : nullptr;
  if (!task || !problem)
    return optSettingsError("no optimization task");

  ordered_json settings;
  try
  {
    settings = ordered_json::parse(jsonString);
  }
  catch (const std::exception& e)
  {
    return optSettingsError(std::string("invalid JSON: ") + e.what());
  }
  if (!settings.is_object())
    return optSettingsError("settings must be a JSON object");

  // validate everything first, so that a failed call changes nothing

  auto isObject = [&settings](const char* key) { return settings.contains(key) && settings[key].is_object(); };
  auto isArray = [&settings](const char* key) { return settings.contains(key) && settings[key].is_array(); };

  CTaskEnum::Method methodType;
  {
    std::string error;
    if (!checkMethodName(*task, settings, methodType, error))
      return optSettingsError(error);
  }

  CTaskEnum::Task subtaskType = CTaskEnum::Task::UnsetTask;
  if (settings.contains("subtask"))
  {
    if (!settings["subtask"].is_string())
      return optSettingsError("subtask must be a string");
    auto name = settings["subtask"].get<std::string>();
    subtaskType = CTaskEnum::TaskName.toEnum(name, CTaskEnum::Task::UnsetTask);
    bool found = false;
    for (const auto& other : *pDataModel->getTaskList())
      found = found || other.getType() == subtaskType;
    if (subtaskType == CTaskEnum::Task::UnsetTask || subtaskType == CTaskEnum::Task::optimization || !found)
      return optSettingsError("'" + name + "' is not a valid subtask");
  }

  std::optional<std::string> objectiveInfix;
  if (settings.contains("objective"))
  {
    if (!settings["objective"].is_string())
      return optSettingsError("objective must be a string");
    std::string infix, error;
    if (!displayExpressionToCNInfix(settings["objective"].get<std::string>(), infix, error))
      return optSettingsError(error);
    objectiveInfix = infix;
  }

  for (const char* key : { "items", "constraints" })
  {
    if (!settings.contains(key))
      continue;
    if (!isArray(key))
      return optSettingsError(std::string(key) + " must be an array");
    for (const auto& item : settings[key])
      if (optItemCN(item).empty())
        return optSettingsError(std::string("cannot resolve ") + key + " entry " + item.dump());
  }

  for (const char* key : { "maximize", "update_model", "scheduled" })
    if (settings.contains(key) && !settings[key].is_boolean())
      return optSettingsError(std::string(key) + " must be true or false");

  // apply

  // problem parameters, also accepted at the top level (as setTaskSettings
  // does)
  if (isObject("problem"))
    setGroupFromJson(problem, settings["problem"]);
  else
    setGroupFromJson(problem, settings);

  if (settings.contains("maximize"))
    problem->setMaximize(settings["maximize"].get<bool>());

  if (subtaskType != CTaskEnum::Task::UnsetTask)
    problem->setSubtaskType(subtaskType);

  bool ok = true;
  if (objectiveInfix)
    ok = problem->setObjectiveFunction(*objectiveInfix) && ok;

  if (settings.contains("items"))
    ok = replaceOptItems(problem, settings["items"], false) && ok;
  if (settings.contains("constraints"))
    ok = replaceOptItems(problem, settings["constraints"], true) && ok;

  if (settings.contains("update_model"))
    task->setUpdateModel(settings["update_model"].get<bool>());
  if (settings.contains("scheduled"))
    task->setScheduled(settings["scheduled"].get<bool>());

  if (isObject("method"))
  {
    // a new method object replaces the old one: switch first, then set its
    // parameters
    if (methodType != CTaskEnum::Method::UnsetMethod)
      ok = task->setMethodType(methodType) && ok;
    setGroupFromJson(task->getMethod(), settings["method"]);
  }

  if (!ok)
    return optSettingsError("not all settings could be applied");

  return true;
}

std::string getFitSettings()
{
  auto* task = getTaskPtr<CFitTask>("Parameter Estimation");
  auto* problem = task ? dynamic_cast<CFitProblem*>(task->getProblem()) : nullptr;
  if (!task || !problem)
    return "";

  ordered_json yaml;

  yaml["update_model"] = task->isUpdateModel();
  yaml["scheduled"] = task->isScheduled();

  yaml["problem"] = convertGroupToJson(problem);

  auto* method = task->getMethod();
  if (method != nullptr)
  {
    yaml["method"] = convertGroupToJson(method);
    yaml["method"]["name"] = method->getObjectName();
  }

  auto& optItems = problem->getOptItemList(false);
  ordered_json items = ordered_json::array();
  addItemsToArray(items, optItems);
  yaml["items"] = items;

  auto& optConstraints = problem->getConstraintList();
  ordered_json constraints = ordered_json::array();
  addItemsToArray(constraints, optConstraints);
  yaml["constraints"] = constraints;

  return yaml.dump(mIndent);
}

nlohmann::ordered_json _getExperimentDefinition(const CExperiment* exp)
{
  ordered_json yaml;
  if (!exp)
    return yaml;

  yaml["name"] = exp->getObjectName();
  yaml["filename"] = exp->getFileName();
  yaml["type"] = CTaskEnum::TaskName[exp->getExperimentType()];
  yaml["separator"] = exp->getSeparator();
  yaml["first_row"] = exp->getFirstRow();
  yaml["last_row"] = exp->getLastRow();
  yaml["num_rows"] = exp->getNumDataRows();
  yaml["num_cols"] = exp->getNumColumns();
  yaml["weight_method"] = CExperiment::WeightMethodName[exp->getWeightMethod()];
  yaml["normalize_per_experiment"] = exp->getNormalizeWeightsPerExperiment();

  // add mapping
  auto& objMap = exp->getObjectMap();
  std::vector<std::string> dependentCns;
  std::vector<std::string> independentCns;
  std::string timeCn;
  for (int i = 0; i < objMap.size(); ++i)
  {
    ordered_json mapping;
    mapping["object_cn"] = objMap.getObjectCN(i);
    mapping["role"] = CExperiment::TypeName[objMap.getRole(i)];
    if (objMap.getRole(i) == CExperiment::Type::dependent)
      dependentCns.push_back(objMap.getObjectCN(i));
    else if (objMap.getRole(i) == CExperiment::Type::independent)
      independentCns.push_back(objMap.getObjectCN(i));
    else if (objMap.getRole(i) == CExperiment::Type::time)
    {
      timeCn = pDataModel->getModel()->getValueReference()->getCN();
      mapping["object_cn"] = timeCn;
    }
    mapping["name"] = objMap.getName(i);
    mapping["scale"] = objMap.getScale(i);
    mapping["default_scale"] = objMap.getDefaultScale(i);
    yaml["mapping"].push_back(mapping);
  }

  // columns
  std::vector<std::string> columns;
  if (!timeCn.empty())
    columns.push_back(timeCn);

  for (const auto& cn : dependentCns)
    columns.push_back(cn);

  for (const auto& cn : independentCns)
    columns.push_back(cn);

  yaml["columns"] = columns;

  return yaml;
}

// The experiments of the fit problem and its validation experiments (the
// cross validation set) share one implementation: every function below takes
// the set, and the public functions only choose it.
static CExperimentSet* getExperimentSet(bool validation)
{
  auto* problem = getFitProblem();
  if (!problem)
    return nullptr;
  if (validation)
    return &problem->getCrossValidationSet();
  return &problem->getExperimentSet();
}

// The validation set also holds its weight and threshold parameters, so its
// size() is larger than its experiment count and a parameter index is not an
// experiment index: look experiments up by name and count them with
// getExperimentCount().
static CExperiment* findExperiment(CExperimentSet* expSet, const std::string& experimentName)
{
  if (!expSet)
    return nullptr;
  return expSet->getExperiment(experimentName);
}

static CExperiment* findExperiment(bool validation, const std::string& experimentName)
{
  ensureModel();
  return findExperiment(getExperimentSet(validation), experimentName);
}

// the definition of an experiment; validation experiments also carry the
// weight and threshold of the validation set
static ordered_json definitionOf(const CExperimentSet* expSet, const CExperiment* exp)
{
  auto yaml = _getExperimentDefinition(exp);
  auto* validationSet = dynamic_cast<const CCrossValidationSet*>(expSet);
  if (exp && validationSet)
  {
    yaml["weight"] = validationSet->getWeight();
    yaml["threshold"] = validationSet->getThreshold();
  }
  return yaml;
}

nlohmann::ordered_json _getExperimentDefinition(const std::string& experimentName)
{
  ensureModel();
  return _getExperimentDefinition(findExperiment(false, experimentName));
}

static std::vector<std::string> experimentNamesOf(bool validation)
{
  ensureModel();
  std::vector<std::string> names;
  auto* expSet = getExperimentSet(validation);
  if (!expSet)
    return names;

  for (size_t i = 0; i < expSet->getExperimentCount(); ++i)
    names.push_back(expSet->getExperiment(i)->getObjectName());
  return names;
}

static std::string experimentDefinitionOf(bool validation, const std::string& experimentName)
{
  ensureModel();
  auto* expSet = getExperimentSet(validation);
  return definitionOf(expSet, findExperiment(expSet, experimentName)).dump(mIndent);
}

static std::string experimentDefinitionsOf(bool validation)
{
  ensureModel();
  ordered_json yaml = ordered_json::array();
  auto* expSet = getExperimentSet(validation);
  if (!expSet)
    return yaml.dump(mIndent);

  for (size_t i = 0; i < expSet->getExperimentCount(); ++i)
    yaml.push_back(definitionOf(expSet, expSet->getExperiment(i)));
  return yaml.dump(mIndent);
}

// rows of time (if any), dependent and (optionally) independent values
static std::vector<std::vector<double>> experimentRows(const CExperiment* exp, bool includeIndependent)
{
  std::vector<std::vector<double>> data;
  if (!exp)
    return data;

  auto& timeData = exp->getTimeData();
  auto& dependentData = exp->getDependentData();
  auto& independentData = exp->getIndependentData();

  for (int i = 0; i < dependentData.numRows(); ++i)
  {
    std::vector<double> row;
    row.push_back(timeData[i]);
    for (int j = 0; j < dependentData.numCols(); ++j)
    {
      row.push_back(dependentData(i, j));
    }
    if (includeIndependent)
      for (int j = 0; j < independentData.numCols(); ++j)
      {
        row.push_back(independentData(i, j));
      }
    data.push_back(row);
  }

  return data;
}

static bool setExperimentDataOf(bool validation, const std::string& experimentName,
  const std::string& fileName,
  const std::vector<std::vector<double>>& data)
{
  ensureModel();
  auto* expSet = getExperimentSet(validation);
  auto* exp = findExperiment(expSet, experimentName);
  if (!exp || data.empty())
    return false;

  // keep the column names if the experiment has a header row; read them
  // before the file is overwritten (fileName may be the current data file)
  const unsigned C_INT32 noHeader = (unsigned C_INT32) C_INVALID_INDEX;
  const bool hasHeader = exp->getHeaderRow() != noHeader && exp->readColumnNames();
  const std::vector<std::string> columnNames = hasHeader ? exp->getColumnNames() : std::vector<std::string>();

  // write data to file using the separator defined in the experiment
  std::ofstream file(fileName);
  if (!file.is_open())
    return false;

  file.precision(std::numeric_limits<double>::max_digits10);

  auto writeRow = [&](const auto& row)
  {
    for (size_t i = 0; i < row.size(); ++i)
    {
      if (i > 0)
        file << exp->getSeparator();
      file << row[i];
    }
    file << "\n";
  };

  if (hasHeader)
    writeRow(columnNames);

  for (const auto& row : data)
    writeRow(row);

  file.close();
  if (file.fail())
    return false;

  // header (if any) in row 1, data directly after it
  exp->setFileName(fileName);
  exp->setHeaderRow(hasHeader ? 1 : noHeader);
  exp->setFirstRow(1);
  exp->setLastRow((unsigned C_INT32) data.size() + (hasHeader ? 1 : 0));

  // re-read the data, as setExperimentFilename does
  return expSet->compile(&(pDataModel->getModel()->getMathContainer()));
}

static bool setExperimentFilenameOf(bool validation, const std::string& experimentName, const std::string& fileName)
{
  ensureModel();

  // check that the file exists
  if (!CDirEntry::exist(fileName))
    return false;

  auto* expSet = getExperimentSet(validation);
  auto* exp = findExperiment(expSet, experimentName);
  if (!exp)
    return false;

  exp->setFileName(fileName);

  // false if the data cannot be read (rows missing in the file, wrong layout);
  // the file name stays set
  return expSet->compile(&(pDataModel->getModel()->getMathContainer()));
}

static bool tryGetExperimentWeightType(const std::string& weightMethodName, CExperiment::WeightMethod& method)
{
  for (int count = 0; !CExperiment::WeightMethodName[count].empty(); ++count)
  {
    if (CExperiment::WeightMethodName[count] == weightMethodName)
    {
      method = static_cast<CExperiment::WeightMethod>(count);
      return true;
    }
  }
  return false;
}

// Sets weight and threshold of the validation set from the optional keys
// "weight" (0 to 1) and "threshold" (unsigned). Returns false for a wrong type
// or value.
static bool applyValidationSettings(CCrossValidationSet& validationSet, const ordered_json& yaml)
{
  auto weight = yaml.find("weight");
  if (weight != yaml.end())
  {
    // COPASI clamps the weight to [0, 1]; reject other values instead
    if (!weight->is_number() || weight->get<double>() < 0 || weight->get<double>() > 1)
      return false;
    validationSet.setWeight(weight->get<double>());
  }

  auto threshold = yaml.find("threshold");
  if (threshold != yaml.end())
  {
    if (!threshold->is_number_unsigned())
      return false;
    validationSet.setThreshold(threshold->get<unsigned C_INT32>());
  }
  return true;
}

static bool setExperimentDefinitionOf(bool validation, const std::string& experimentName, const std::string& definition)
{
  ensureModel();
  auto* expSet = getExperimentSet(validation);
  auto* exp = findExperiment(expSet, experimentName);
  if (!exp)
    return false;

  try
  {
    ordered_json yaml = ordered_json::parse(definition);
    CExperiment::WeightMethod weightMethod;
    if (!yaml.contains("weight_method") || !yaml["weight_method"].is_string()
      || !tryGetExperimentWeightType(yaml["weight_method"].get<std::string>(), weightMethod))
      return false;
    const auto firstRow = yaml["first_row"].get<unsigned C_INT32>();
    const auto lastRow = yaml["last_row"].get<unsigned C_INT32>();
    if (firstRow > lastRow)
      return false;
    auto* validationSet = dynamic_cast<CCrossValidationSet*>(expSet);
    if (validationSet && !applyValidationSettings(*validationSet, yaml))
      return false;
    exp->setFileName(yaml["filename"].get<std::string>());
    exp->setSeparator(yaml["separator"].get<std::string>());
    exp->setWeightMethod(weightMethod);
    // COPASI rejects a first row after the current last row (and a last row
    // before the current first row), so set them in an order that works
    const bool rowsSet = firstRow > exp->getLastRow()
      ? exp->setLastRow(lastRow) && exp->setFirstRow(firstRow)
      : exp->setFirstRow(firstRow) && exp->setLastRow(lastRow);
    if (!rowsSet)
      return false;
    exp->setNormalizeWeightsPerExperiment(yaml["normalize_per_experiment"].get<bool>());

    // false if the data cannot be read with the new definition; the
    // definition stays set (e.g. to change the file name next)
    return expSet->compile(&(pDataModel->getModel()->getMathContainer()));
  }
  catch (const std::exception&)
  {
    return false;
  }
}

std::vector<std::string> getExperimentNames()
{
  return experimentNamesOf(false);
}

std::string getExperimentDefinition(const std::string& experimentName)
{
  return experimentDefinitionOf(false, experimentName);
}

std::string getExperimentDefinitions()
{
  return experimentDefinitionsOf(false);
}

std::vector<std::vector<double>> getExperimentData(const std::string& experimentName, bool includeIndependent/* = true*/)
{
  return experimentRows(findExperiment(false, experimentName), includeIndependent);
}

bool setExperimentData(const std::string& experimentName,
  const std::string& fileName,
  const std::vector<std::vector<double>>& data)
{
  return setExperimentDataOf(false, experimentName, fileName, data);
}

bool setExperimentFilename(const std::string& experimentName, const std::string& fileName)
{
  return setExperimentFilenameOf(false, experimentName, fileName);
}

bool setExperimentDefinition(const std::string& experimentName, const std::string& definition)
{
  return setExperimentDefinitionOf(false, experimentName, definition);
}

std::vector<std::string> getValidationNames()
{
  return experimentNamesOf(true);
}

std::string getValidationDefinition(const std::string& experimentName)
{
  return experimentDefinitionOf(true, experimentName);
}

std::string getValidationDefinitions()
{
  return experimentDefinitionsOf(true);
}

std::vector<std::vector<double>> getValidationData(const std::string& experimentName, bool includeIndependent/* = true*/)
{
  return experimentRows(findExperiment(true, experimentName), includeIndependent);
}

bool setValidationData(const std::string& experimentName,
  const std::string& fileName,
  const std::vector<std::vector<double>>& data)
{
  return setExperimentDataOf(true, experimentName, fileName, data);
}

bool setValidationFilename(const std::string& experimentName, const std::string& fileName)
{
  return setExperimentFilenameOf(true, experimentName, fileName);
}

bool setValidationDefinition(const std::string& experimentName, const std::string& definition)
{
  return setExperimentDefinitionOf(true, experimentName, definition);
}

std::string getValidationSettings()
{
  ensureModel();
  ordered_json yaml = ordered_json::object();
  auto* validationSet = dynamic_cast<CCrossValidationSet*>(getExperimentSet(true));
  if (validationSet)
  {
    yaml["weight"] = validationSet->getWeight();
    yaml["threshold"] = validationSet->getThreshold();
  }
  return yaml.dump(mIndent);
}

bool setValidationSettings(const std::string& settings)
{
  ensureModel();
  auto* validationSet = dynamic_cast<CCrossValidationSet*>(getExperimentSet(true));
  if (!validationSet)
    return false;
  try
  {
    auto yaml = ordered_json::parse(settings);
    return yaml.is_object() && applyValidationSettings(*validationSet, yaml);
  }
  catch (const std::exception&)
  {
    return false;
  }
}

static nlohmann::json experimentFitBase(CExperiment* exp)
{
  nlohmann::json expData;
  if (!exp)
    return expData;

  expData["name"] = exp->getObjectName();
  expData["type"] = CTaskEnum::TaskName[exp->getExperimentType()];
  // from the experiment itself: a lookup by name would search the experiment
  // set, also for validation experiments
  expData["exp_data"] = experimentRows(exp, false);
  return expData;
}

bool computeCurrentFitSolution()
{
  ensureModel();
  auto* task = getTaskPtr<CFitTask>("Parameter Estimation");
  auto* problem = task ? dynamic_cast<CFitProblem*>(task->getProblem()) : nullptr;
  if (!task || !problem)
    return false;

  std::string peSettings = getTaskSettings("Parameter Estimation");
  task->setMethodType(CTaskEnum::Method::Statistics);
  problem->setCalculateStatistics(false);
  problem->setCreateParameterSets(false);
  task->setUpdateModel(true);

  bool success = false;
  // as in runParameterEstimation: an earlier error would block initialize
  CCopasiMessage::clearDeque();
  if (task->initialize(CCopasiTask::OUTPUT_UI, nullptr, nullptr))
  {
    success = task->process(false);
    if (!task->restore(true))
      success = false;
  }

  setTaskSettings("Parameter Estimation", peSettings);
  return success;
}

static nlohmann::json _computeFitTrajectory(CExperiment* exp)
{
  nlohmann::json expData = experimentFitBase(exp);
  if (!exp)
    return expData;

  exp->updateModelWithIndependentData(0);

  auto& times = exp->getTimeData();
  if (times.size() == 0)
    return expData;

  std::stringstream timeVals;
  for (auto& val : times)
    timeVals << val << " ";


  CTrajectoryTask* timeCourseTask = getTaskPtr<CTrajectoryTask>("Time-Course");
  CTrajectoryProblem* timeCourseProblem = timeCourseTask ? dynamic_cast<CTrajectoryProblem*>(timeCourseTask->getProblem()) : nullptr;
  if (!timeCourseTask || !timeCourseProblem)
    return expData;

  std::string timeCourseSettings = getTaskSettings("Time-Course");
  timeCourseProblem->setValues(timeVals.str());
  timeCourseProblem->setUseValues(true);

  timeCourseProblem->setTimeSeriesRequested(false);
  timeCourseProblem->setOutputStartTime(times[0]);
  timeCourseProblem->setStartInSteadyState(exp->getTimeSeriesStartInSteadyState());

  CDataHandler dataHandler;
  std::vector<std::string> duringNames;

  duringNames.push_back(pDataModel->getModel()->getValueReference()->getCN());
  dataHandler.addDuringName(pDataModel->getModel()->getValueReference()->getCN());

  for (auto& [pObj, index] : exp->getDependentObjectsMap())
  {
    duringNames.push_back(pObj->getCN());
    dataHandler.addDuringName(pObj->getCN());
  }

  {
    DataHandlerInterfaceGuard guard(pDataModel, &dataHandler);
    timeCourseTask->initialize(CCopasiTask::OUTPUT_UI, pDataModel, nullptr);
    timeCourseTask->process(true);
    timeCourseTask->restore(true);
  }

  expData["dependent_cn"] = duringNames;
  expData["simulated_data"] = dataHandler.getDuringData();

  setTaskSettings("Time-Course", timeCourseSettings);
  dataHandler.cleanup();
  return expData;
}

std::string computeFitTrajectory(const std::string& experimentName)
{
  auto* exp = findExperiment(false, experimentName);
  if (!exp)
    return "";
  return _computeFitTrajectory(exp).dump(mIndent);
}

std::string computeValidationTrajectory(const std::string& experimentName)
{
  auto* exp = findExperiment(true, experimentName);
  if (!exp)
    return "";
  return _computeFitTrajectory(exp).dump(mIndent);
}

static nlohmann::json _computeFitSteadyState(CExperiment* exp)
{
  nlohmann::json expData = experimentFitBase(exp);
  if (!exp)
    return expData;

  exp->updateModelWithIndependentData(0);

  CSteadyStateTask* steadyStateTask = getTaskPtr<CSteadyStateTask>("Steady-State");
  CSteadyStateProblem* steadyStateProblem = steadyStateTask ? dynamic_cast<CSteadyStateProblem*>(steadyStateTask->getProblem()) : nullptr;
  if (!steadyStateTask || !steadyStateProblem)
    return expData;

  std::string steadyStateSettings = getTaskSettings("Steady-State");

  CDataHandler dataHandler;
  std::vector<std::string> names;

  for (auto& [pObj, index] : exp->getDependentObjectsMap())
  {
    names.push_back(pObj->getCN());
    dataHandler.addAfterName(pObj->getCN());
  }

  {
    DataHandlerInterfaceGuard guard(pDataModel, &dataHandler);
    steadyStateTask->initialize(CCopasiTask::OUTPUT_UI, pDataModel, nullptr);
    steadyStateTask->process(false);
    steadyStateTask->restore(true);
  }

  expData["dependent_cn"] = names;
  expData["simulated_data"] = dataHandler.getAfterData();

  dataHandler.cleanup();
  setTaskSettings("Steady-State", steadyStateSettings);
  return expData;
}

std::string computeFitSteadyState(const std::string& experimentName)
{
  auto* exp = findExperiment(false, experimentName);
  if (!exp)
    return "";
  return _computeFitSteadyState(exp).dump(mIndent);
}

std::string computeValidationSteadyState(const std::string& experimentName)
{
  auto* exp = findExperiment(true, experimentName);
  if (!exp)
    return "";
  return _computeFitSteadyState(exp).dump(mIndent);
}

// The current fit of each experiment of the experiment set, or of the
// validation set. Fit items apply to the experiments (validation experiments)
// they list, or to all if they list none.
static std::string currentFitOf(bool validation, bool computeCurrentSolution)
{
  ensureModel();
  auto* problem = getFitProblem();
  if (!problem)
    return "[]";

  if (computeCurrentSolution && !computeCurrentFitSolution())
    return "[]";

  auto results = nlohmann::json::array();
  CExperimentSet& expSet = *getExperimentSet(validation);
  auto itemExperimentCount = [validation](const CFitItem* pItem)
    { return validation ? pItem->getCrossValidationCount() : pItem->getExperimentCount(); };
  auto itemExperimentKey = [validation](const CFitItem* pItem, size_t i) -> const std::string&
    { return validation ? pItem->getCrossValidation(i) : pItem->getExperiment(i); };
  auto& optItems = problem->getOptItemList(false);

  // write values from current solution into optItems. Without a solution (no
  // fit or computeCurrentFitSolution yet) return an empty array rather than
  // computing one here, which can be costly. COPASI sizes the solution when
  // it initializes the problem and fills it with NaN until a solution exists.
  auto sols = problem->getSolutionVariables(false);
  if (sols.size() == 0 || sols.size() != optItems.size()
      || std::any_of(sols.begin(), sols.end(), [](C_FLOAT64 value) { return std::isnan(value); }))
    return "[]";
  for (size_t i = 0; i < sols.size() && i < optItems.size(); ++i)
  {
    auto* item = dynamic_cast<CFitItem*>(optItems[i]);
    if (item != NULL)
      item->setItemValue(sols[i], COptItem::CheckPolicyFlag::None);
  }

  auto& pContainer = pDataModel->getModel()->getMathContainer();
  auto& mCompleteInitialState = pContainer.getCompleteInitialState();

  std::vector< CObjectInterface::ObjectSet > ObjectSet;
  ObjectSet.resize(expSet.getExperimentCount());
  size_t i, Index, imax = expSet.getExperimentCount();

  // Build a matrix of experiment and experiment local items.
  CMatrix<CFitItem*> mExperimentValues;
  mExperimentValues.resize(expSet.getExperimentCount(), optItems.size());
  mExperimentValues = NULL;

  CVector<CCore::CUpdateSequence> mExperimentInitialUpdates;
  mExperimentInitialUpdates.resize(expSet.getExperimentCount());

  auto it = optItems.begin();
  auto end = optItems.end();

  for (int j = 0; it != end; ++it, ++j)
  {
    auto* pItem = dynamic_cast<CFitItem*>(*it);

    if (pItem == NULL)
      continue;

    // We cannot directly change the container values as multiple parameters
    // may point to the same value.

    imax = itemExperimentCount(pItem);

    if (imax == 0)
    {
      for (i = 0, imax = expSet.getExperimentCount(); i < imax; i++)
      {
        const CObjectInterface* object = pItem->getItemObject();

        if (object != NULL)
        {
          mExperimentValues(i, j) = pItem;
          ObjectSet[i].insert(object);
        }
      }
    }
    else
    {
      for (i = 0; i < imax; i++)
      {
        if ((Index = expSet.keyToIndex(itemExperimentKey(pItem, i))) == C_INVALID_INDEX)
          return "[]";

        const CObjectInterface* object = pItem->getItemObject();

        if (object != NULL)
        {
          mExperimentValues(Index, j) = pItem;
          //std::cout << " setting Index: " << Index << " and i: " << j << " for experiment: " << pItem->getExperiment(i) << std::endl;
          ObjectSet[Index].insert(object);
        }
      };
    }


    // Create a joined sequence of update methods for parameters and independent values.
    for (i = 0, imax = expSet.getExperimentCount(); i < imax; i++)
    {
      pContainer.getInitialDependencies().getUpdateSequence(mExperimentInitialUpdates[i], CCore::SimulationContext::UpdateMoieties, ObjectSet[i], pContainer.getInitialStateObjects());
    }


  }

  for (size_t i = 0; i < expSet.getExperimentCount(); ++i)
  {
    auto* exp = expSet.getExperiment(i);
    if (!exp)
      continue;

    CFitItem** ppUpdate = mExperimentValues[i];
    CFitItem** ppUpdateEnd = ppUpdate + optItems.size();

    /*pContainer.fetchInitialState();
    pContainer.updateInitialValues(CCore::Framework::ParticleNumbers);
    pContainer.applyInitialValues();
    pContainer.updateSimulatedValues(false);
    pContainer.updateTransientDataValues();*/

    // set the global and experiment local fit item values.
    for (; ppUpdate != ppUpdateEnd; ppUpdate++)
      if (*ppUpdate)
      {
        C_FLOAT64 Value = (*ppUpdate)->getItemValue();
        //(*ppUpdate)->COptItem::setItemValue(Value, COptItem::CheckPolicyFlag::None);
        setValueByName((*ppUpdate)->getObjectCN(), Value);
      }

    /*pContainer.applyUpdateSequence(mExperimentInitialUpdates[i]);
    exp->updateModelWithIndependentData(0);
    pContainer.pushAllTransientValues();
    pContainer.pushInitialState();*/



    if (exp->getExperimentType() == CTaskEnum::Task::timeCourse)
      results.push_back(_computeFitTrajectory(exp));
    else
      results.push_back(_computeFitSteadyState(exp));

    //pContainer.setCompleteInitialState(CompleteExperimentInitialState);
  }
  return results.dump(mIndent);
}

std::string getCurrentFit(bool computeCurrentSolution /*=true*/)
{
  return currentFitOf(false, computeCurrentSolution);
}

std::string getCurrentValidationFit(bool computeCurrentSolution /*=true*/)
{
  return currentFitOf(true, computeCurrentSolution);
}

std::string getTaskSettings(const std::string& taskName)
{
  ensureModel();
  ordered_json yaml;
  if (pDataModel == nullptr || pDataModel->getTaskList() == nullptr)
    return yaml.dump(mIndent);
  if (pDataModel->getTaskList()->getIndex(taskName) == C_INVALID_INDEX)
    return yaml.dump(mIndent);

  auto& task = (*pDataModel->getTaskList())[taskName];

  // tasks with their own settings function: same keys and more
  switch (task.getType())
  {
  case CTaskEnum::Task::optimization:
    return getOptSettings();
  case CTaskEnum::Task::mca:
    return getMcaSettings();
  case CTaskEnum::Task::lna:
    return getLNASettings();
  case CTaskEnum::Task::scan:
    return getScanSettings();
  case CTaskEnum::Task::sens:
    return getSensitivitySettings();
  default:
    break;
  }

  yaml["update_model"] = task.isUpdateModel();
  yaml["scheduled"] = task.isScheduled();

  auto* problem = task.getProblem();
  if (problem == nullptr)
    return yaml.dump(mIndent);

  yaml["problem"] = convertGroupToJson(problem);

  auto* method = task.getMethod();
  if (method != nullptr)
  {
    yaml["method"] = convertGroupToJson(method);
    yaml["method"]["name"] = method->getObjectName();
  }
  return yaml.dump(mIndent);
}

std::vector<std::string> getAvailableMethods(const std::string& taskName)
{
  ensureModel();
  if (pDataModel->getTaskList()->getIndex(taskName) == C_INVALID_INDEX)
    return {};

  auto& task = (*pDataModel->getTaskList())[taskName];
  auto& methods = task.getValidMethods();
  std::vector<std::string> methodNames;
  int count = 0;
  for (const auto & a : methods.annotations())
  {
    methodNames.push_back(a);
    count++;
  }
return methodNames;
}

void setTimeCourseSettings(const std::string& settings)
{
  ensureModel();
  try
  {
    ordered_json yaml = ordered_json::parse(settings);
    applyYaml(yaml);
  }
  catch (const std::exception&)
  {
  }
}

std::string simulateYaml(const std::string& processingYaml, bool includeData)
{
  try
  {
    auto yaml = nlohmann::ordered_json::parse(processingYaml);
    return simulateJSON(yaml, includeData);
  }
  catch (const std::exception& e)
  {
    return jsonError(e.what());
  }
}

std::string simulate(bool includeData)
{
  ordered_json yaml;
  return simulateJSON(yaml, includeData);
}

std::string simulateEx(double timeStart, double timeEnd, int numPoints, bool includeData)
{
  ordered_json yaml;
  numPoints = numPoints > 1 ? numPoints - 1 : numPoints;
  if (numPoints < 1)
    numPoints = 1;

  // agreed simulation API: continue from the current state,
  // labelled as timeStart, for timeEnd - timeStart
  yaml["problem"]["StepNumber"] = numPoints;
  yaml["problem"]["OutputStartTime"] = timeStart;
  yaml["problem"]["Duration"] = timeEnd - timeStart;
  double stepSize = (timeEnd - timeStart) / numPoints;
  yaml["problem"]["StepSize"] = stepSize;
  yaml["problem"]["AutomaticStepSize"] = false;
  auto result = simulateLabelledJSON(yaml, includeData, &timeStart);

  // The interval stays in the time course settings (as before). Its output
  // start was absolute for this run; make it the model's initial time, so that
  // simulate() with these settings records the whole interval.
  auto* task = getTaskPtr<CTrajectoryTask>("Time-Course");
  auto* problem = task ? dynamic_cast<CTrajectoryProblem*>(task->getProblem()) : nullptr;
  if (problem != nullptr && pDataModel != nullptr && pDataModel->getModel() != nullptr)
    problem->setOutputStartTime(pDataModel->getModel()->getInitialTime());

  return result;
}

std::vector<std::string> getReactionNames()
{
  return mReactionOrder;
}

std::vector<std::string> getReactionIds()
{
  return orderedIds(mReactionOrder, mReactions);
}

std::vector<double> getReactionRates()
{
  return orderedValues(mReactionOrder, mReactions);
}

std::vector<std::string> getFloatingSpeciesNames()
{
  return mFloatingSpeciesOrder;
}

std::vector<std::string> getFloatingSpeciesIds()
{
  return orderedIds(mFloatingSpeciesOrder, mFloatingSpecies);
}

std::vector<double> getFloatingSpeciesConcentrations()
{
  return orderedValues(mFloatingSpeciesOrder, mFloatingSpecies);
}

std::vector<double> getRatesOfChange()
{
  std::vector<double> rates;
  rates.reserve(mFloatingSpeciesOrder.size());
  for (const auto& name : mFloatingSpeciesOrder)
  {
    auto it = mFloatingSpecies.find(name);
    if (it != mFloatingSpecies.end() && it->second.pRates != nullptr)
      rates.push_back(*it->second.pRates);
    else
      rates.push_back(std::numeric_limits<double>::quiet_NaN());
  }
  return rates;
}

std::vector<std::string> getBoundarySpeciesNames()
{
  return mBoundarySpeciesOrder;
}

std::vector<std::string> getBoundarySpeciesIds()
{
  return orderedIds(mBoundarySpeciesOrder, mBoundarySpecies);
}

std::vector<double> getBoundarySpeciesConcentrations()
{
  return orderedValues(mBoundarySpeciesOrder, mBoundarySpecies);
}

std::vector<std::string> getCompartmentNames()
{
  return mCompartmentOrder;
}

std::vector<std::string> getCompartmentIds()
{
  return orderedIds(mCompartmentOrder, mCompartments);
}

std::vector<double> getCompartmentSizes()
{
  return orderedValues(mCompartmentOrder, mCompartments);
}

std::vector<std::string> getGlobalParameterNames()
{
  return mGlobalParameterOrder;
}

std::vector<std::string> getGlobalParameterIds()
{
  return orderedIds(mGlobalParameterOrder, mGlobalParameters);
}

std::vector<double> getGlobalParameterValues()
{
  return orderedValues(mGlobalParameterOrder, mGlobalParameters);
}

std::vector<std::string> getLocalParameterNames()
{
  return mLocalParameterOrder;
}

std::vector<double> getLocalParameterValues()
{
  return orderedValues(mLocalParameterOrder, mLocalParameters);
}

double oneStep(double startTime, double stepSize)
{
  // agreed simulation API: continue from the current state,
  // labelled as startTime, for stepSize. Before, Duration was startTime +
  // stepSize, so every step integrated further than the last.
  try
  {
    ensureModel();
    auto* task = getTaskPtr<CTrajectoryTask>("Time-Course");
    auto* problem = task ? dynamic_cast<CTrajectoryProblem*>(task->getProblem()) : nullptr;
    if (problem == nullptr)
      return std::numeric_limits<double>::quiet_NaN();

    // a step must not change the time course settings used by simulate()
    const bool automatic = problem->getAutomaticStepSize();
    const C_FLOAT64 duration = problem->getDuration();
    const unsigned C_INT32 steps = problem->getStepNumber();
    const C_FLOAT64 outputStart = problem->getOutputStartTime();

    ordered_json yaml;
    yaml["problem"]["AutomaticStepSize"] = false;
    yaml["problem"]["Duration"] = stepSize;
    yaml["problem"]["StepNumber"] = 1;
    yaml["problem"]["OutputStartTime"] = startTime;

    CTrajectoryTask* pTask = nullptr;
    auto error = runTimeCourse(yaml, &startTime, pTask);

    problem->setAutomaticStepSize(automatic);
    problem->setDuration(duration);
    problem->setStepNumber(steps);
    problem->setOutputStartTime(outputStart);

    if (!error.empty())
      return std::numeric_limits<double>::quiet_NaN();
  }
  catch (...)
  {
    return std::numeric_limits<double>::quiet_NaN();
  }
  return startTime + stepSize;
}

std::vector<std::string> getSelectionList()
{
  return mSelectionList;
}

void resetSelectionList()
{
  ensureModel();

  mSelectionList.clear();
  mSelectionList.push_back("Time");

  if (pDataModel == nullptr || pDataModel->getModel() == nullptr)
    return;

  auto* pModel = pDataModel->getModel();

  for (auto& metab : pModel->getMetabolites())
  {
    if (metab.getStatus() != CModelEntity::Status::FIXED)
      mSelectionList.push_back(metab.getObjectName());
  }

  for (auto& compartment : pModel->getCompartments())
  {
    if (compartment.getStatus() != CModelEntity::Status::FIXED)
      mSelectionList.push_back(compartment.getObjectName());
  }

  for (auto& param : pModel->getModelValues())
  {
    if (param.getStatus() != CModelEntity::Status::FIXED)
      mSelectionList.push_back(param.getObjectName());
  }

  setSelectionList(mSelectionList);
}

std::vector<double> getSelectionValues()
{
  std::vector<double> values;
  values.reserve(mSelectedValues.size());
  for (auto* pValue : mSelectedValues)
  {
    values.push_back(pValue ? *pValue : std::numeric_limits<double>::quiet_NaN());
  }
  return values;
}

std::string getLastMessages()
{
  return CCopasiMessage::getAllMessageText();
}

void clearMessages()
{
  CCopasiMessage::clearDeque();
}

bool getAutoUpdateModel()
{
  return mAutoUpdateModel;
}

void setAutoUpdateModel(bool autoUpdate)
{
  mAutoUpdateModel = autoUpdate;
}

#ifdef __EMSCRIPTEN__
// String for copasi / sbml / sedml, a Uint8Array copy for combine (a JS
// string would corrupt the zip), null on error.
static emscripten::val saveModelToJs(const std::string& options)
{
  bool isBinary = false;
  std::string result = saveModelImpl(options, &isBinary);
  if (result.empty())
    return emscripten::val::null();
  if (!isBinary)
    return emscripten::val(result);
  emscripten::val view(emscripten::typed_memory_view(
    result.size(), reinterpret_cast<const unsigned char*>(result.data())));
  return emscripten::val::global("Uint8Array").new_(view);
}

EMSCRIPTEN_BINDINGS(copasi_binding)
{
  register_vector<int>("IntVector");
  register_vector<char>("CharVector");
  register_vector<float>("FloatVector");
  register_vector<double>("DoubleVector");
  register_vector<std::vector<double>>("DoubleVectorVector");
  register_vector<std::string>("StringVector");

  emscripten::function("initCps", &initCps);
  emscripten::function("destroy", &destroyAPI);
  emscripten::function("getVersion", &getVersion);
  emscripten::function("getMessages", optional_override([]()
    { return getMessages(0, std::string()); }));
  emscripten::function("getMessages", optional_override([](int start)
    { return getMessages(start, std::string()); }));
  emscripten::function("getMessages", &getMessages);
  emscripten::function("getModelInfo", &getModelInfo);
  emscripten::function("applyModelChanges", &applyModelChanges);
  emscripten::function("loadFromFile", &loadFromFile);
  emscripten::function("loadCombineArchive", &loadCombineArchive);
  emscripten::function("loadCombineArchiveFromBytes", &loadCombineArchiveFromBytes);
  emscripten::function("saveModel", optional_override([]()
    { return saveModelToJs(std::string()); }));
  emscripten::function("saveModel", optional_override([](const std::string& options)
    { return saveModelToJs(options); }));
  emscripten::function("loadModel", &loadModel);
  emscripten::function("newModel", &newModel);
  emscripten::function("reset", &reset);
  emscripten::function("resetAll", &resetAll);
  emscripten::function("updateInitialState", &updateInitialState);
  emscripten::function("applyInitialState", &applyInitialState);
  emscripten::function("simulate", optional_override([]()
    { return simulate(true); }));
  emscripten::function("simulate", optional_override([](bool includeData)
    { return simulate(includeData); }));
  emscripten::function("simulateYaml", optional_override([](const std::string& processingYaml)
    { return simulateYaml(processingYaml, true); }));
  emscripten::function("simulateYaml", optional_override([](const std::string& processingYaml, bool includeData)
    { return simulateYaml(processingYaml, includeData); }));
  emscripten::function("simulateEx", optional_override([](double timeStart, double timeEnd, int numPoints)
    { return simulateEx(timeStart, timeEnd, numPoints, true); }));
  emscripten::function("simulateEx", optional_override([](double timeStart, double timeEnd, int numPoints, bool includeData)
    { return simulateEx(timeStart, timeEnd, numPoints, includeData); }));
  emscripten::function("getSimulationMatrix", optional_override([]()
    {
      const auto& data = getSimulationMatrixData();
      emscripten::val result = emscripten::val::object();
      result.set("rows", getSimulationMatrixRows());
      result.set("cols", getSimulationMatrixCols());
      if (data.empty())
        result.set("data", emscripten::val::global("Float64Array").new_(0));
      else
        result.set("data", emscripten::val(emscripten::typed_memory_view(data.size(), data.data())));
      return result;
    }));
  emscripten::function("getSimulationResults", &getSimulationResults);
  emscripten::function("getTimeCourseSettings", &getTimeCourseSettings);
  emscripten::function("setTimeCourseSettings", &setTimeCourseSettings);
  emscripten::function("getTaskSettings", &getTaskSettings);
  emscripten::function("setTaskSettings", &setTaskSettings);
  emscripten::function("runTask", &runTask);
  emscripten::function("getAvailableMethods", &getAvailableMethods);
  emscripten::function("setMethod", &setMethod);
  emscripten::function("getFloatingSpeciesNames", &getFloatingSpeciesNames);
  emscripten::function("getFloatingSpeciesIds", &getFloatingSpeciesIds);
  emscripten::function("getBoundarySpeciesNames", &getBoundarySpeciesNames);
  emscripten::function("getBoundarySpeciesIds", &getBoundarySpeciesIds);
  emscripten::function("getFloatingSpeciesConcentrations", &getFloatingSpeciesConcentrations);
  emscripten::function("getBoundarySpeciesConcentrations", &getBoundarySpeciesConcentrations);
  emscripten::function("getRatesOfChange", &getRatesOfChange);
  emscripten::function("getReactionNames", &getReactionNames);
  emscripten::function("getReactionIds", &getReactionIds);
  emscripten::function("getReactionRates", &getReactionRates);
  emscripten::function("getSimulationResults2D", &getSimulationResults2D);
  emscripten::function("getCompartmentNames", &getCompartmentNames);
  emscripten::function("getCompartmentIds", &getCompartmentIds);
  emscripten::function("getCompartmentSizes", &getCompartmentSizes);
  emscripten::function("getGlobalParameterNames", &getGlobalParameterNames);
  emscripten::function("getGlobalParameterIds", &getGlobalParameterIds);
  emscripten::function("getGlobalParameterValues", &getGlobalParameterValues);
  emscripten::function("getLocalParameterNames", &getLocalParameterNames);
  emscripten::function("getLocalParameterValues", &getLocalParameterValues);

  emscripten::function("getModelValue", &getValue);
  emscripten::function("setModelValue", &setValue);
  emscripten::function("setValueByName", &setValueByName);

  emscripten::function("oneStep", &oneStep);
  emscripten::function("steadyState", &steadyState);
  emscripten::function("getStabilityAnalysis", &getStabilityAnalysis);
  emscripten::function("getSteadyStateStatus", &getSteadyStateStatus);
  emscripten::function("getSteadyStateProtocol", &getSteadyStateProtocol);
  emscripten::function("computeMca", &computeMca);
  emscripten::function("getMcaProtocol", &getMcaProtocol);
  emscripten::function("getMcaSettings", &getMcaSettings);
  emscripten::function("setMcaSettings", &setMcaSettings);
  emscripten::function("runLNA", &runLNA);
  emscripten::function("getLNAResults", &getLNAResults);
  emscripten::function("runLyapunov", &runLyapunov);
  emscripten::function("getLyapunovResults", &getLyapunovResults);
  emscripten::function("getMoieties", &getMoieties);
  emscripten::function("getElementaryFluxModes", &getElementaryFluxModes);
  emscripten::function("getSensitivitySettings", &getSensitivitySettings);
  emscripten::function("setSensitivitySettings", &setSensitivitySettings);
  emscripten::function("runSensitivities", &runSensitivities);
  emscripten::function("getSensitivityOptions", &getSensitivityOptions);
  emscripten::function("getSensitivityResults", &getSensitivityResults);
  emscripten::function("getScanSettings", &getScanSettings);
  emscripten::function("setScanSettings", &setScanSettings);
  emscripten::function("getScanItems", &getScanItems);
  emscripten::function("setScanItems", &setScanItems);
  emscripten::function("addScanItem", &addScanItem);
  emscripten::function("runScan", &runScan);
  emscripten::function("getLNASettings", &getLNASettings);
  emscripten::function("setLNASettings", &setLNASettings);
  emscripten::function("runOptimization", &runOptimization);
  emscripten::function("getOptItems", &getOptItems);
  emscripten::function("getOptConstraints", &getOptConstraints);
  emscripten::function("setOptItems", &setOptItems);
  emscripten::function("setOptConstraints", &setOptConstraints);
  emscripten::function("getOptSolution", &getOptSolution);
  emscripten::function("getOptStatistic", &getOptStatistic);
  emscripten::function("getOptSettings", &getOptSettings);
  emscripten::function("setOptSettings", &setOptSettings);
  emscripten::function("runParameterEstimation", &runParameterEstimation);
  emscripten::function("getFitSolution", &getFitSolution);
  emscripten::function("getFitItems", &getFitItems);
  emscripten::function("getFitConstraints", &getFitConstraints);
  emscripten::function("setFitItems", &setFitItems);
  emscripten::function("setFitConstraints", &setFitConstraints);
  emscripten::function("getFitStatistic", &getFitStatistic);
  emscripten::function("getFitSettings", &getFitSettings);

  emscripten::function("getSelectionList", &getSelectionList);
  emscripten::function("getSelectedValues", &getSelectionValues);
  emscripten::function("setSelectionList", &setSelectionList);
  emscripten::function("resetSelectionList", &resetSelectionList);

  emscripten::function("getJacobian", &getJacobian);
  emscripten::function("getJacobian2D", &getJacobian2D);
  emscripten::function("getEigenValues2D", &getEigenValues2D);
  emscripten::function("getJacobianReduced", &getJacobianReduced);
  emscripten::function("getJacobianReduced2D", &getJacobianReduced2D);
  emscripten::function("getEigenValuesReduced2D", &getEigenValuesReduced2D);

  emscripten::function("getStoichiometryMatrix", &getStoichiometryMatrix);
  emscripten::function("getLinkMatrix", &getLinkMatrix);

  // mca results
  emscripten::function("getFluxControlCoefficients", &getFluxControlCoefficients);
  emscripten::function("getFluxControlCoefficients2D", &getFluxControlCoefficients2D);
  emscripten::function("getConcentrationControlCoefficients", &getConcentrationControlCoefficients);
  emscripten::function("getConcentrationControlCoefficients2D", &getConcentrationControlCoefficients2D);
  emscripten::function("getElasticities", &getElasticities);
  emscripten::function("getElasticities2D", &getElasticities2D);

  // messages
  emscripten::function("getLastMessages", &getLastMessages);
  emscripten::function("clearMessages", &clearMessages);

  // experiments
  emscripten::function("getExperimentNames", &getExperimentNames);
  emscripten::function("getExperimentDefinition", &getExperimentDefinition);
  emscripten::function("getExperimentDefinitions", &getExperimentDefinitions);
  emscripten::function("getExperimentData", optional_override([](const std::string& experimentName)
    { return getExperimentData(experimentName); }));
  emscripten::function("getExperimentData", optional_override([](const std::string& experimentName, bool includeIndependent)
    { return getExperimentData(experimentName, includeIndependent); }));
  emscripten::function("setExperimentData", &setExperimentData);
  emscripten::function("setExperimentFilename", &setExperimentFilename);
  emscripten::function("setExperimentDefinition", &setExperimentDefinition);
  emscripten::function("computeCurrentFitSolution", &computeCurrentFitSolution);
  emscripten::function("computeFitTrajectory", &computeFitTrajectory);
  emscripten::function("computeFitSteadyState", &computeFitSteadyState);
  emscripten::function("getCurrentFit", &getCurrentFit);
  emscripten::function("getValidationNames", &getValidationNames);
  emscripten::function("getValidationDefinition", &getValidationDefinition);
  emscripten::function("getValidationDefinitions", &getValidationDefinitions);
  emscripten::function("getValidationData", optional_override([](const std::string& experimentName)
    { return getValidationData(experimentName, true); }));
  emscripten::function("getValidationData", optional_override([](const std::string& experimentName, bool includeIndependent)
    { return getValidationData(experimentName, includeIndependent); }));
  emscripten::function("setValidationData", &setValidationData);
  emscripten::function("setValidationFilename", &setValidationFilename);
  emscripten::function("setValidationDefinition", &setValidationDefinition);
  emscripten::function("getValidationSettings", &getValidationSettings);
  emscripten::function("setValidationSettings", &setValidationSettings);
  emscripten::function("computeValidationTrajectory", &computeValidationTrajectory);
  emscripten::function("computeValidationSteadyState", &computeValidationSteadyState);
  emscripten::function("getCurrentValidationFit", &getCurrentValidationFit);
  emscripten::function("getFim", &getFim);
  emscripten::function("getCorrelationMatrix", &getCorrelationMatrix);

  // auto update model
  emscripten::function("getAutoUpdateModel", &getAutoUpdateModel);
  emscripten::function("setAutoUpdateModel", &setAutoUpdateModel);

  emscripten::function("convertToIrreversible", &convertToIrreversible);

  emscripten::function("getIndent", &getIndent);
  emscripten::function("setIndent", &setIndent);
  emscripten::function("getPreserve", &getPreserve);
  emscripten::function("setPreserve", &setPreserve);

}
#endif