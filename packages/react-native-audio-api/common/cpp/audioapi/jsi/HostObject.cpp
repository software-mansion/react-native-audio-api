#include <audioapi/jsi/HostObject.h>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

//  set this value to 1 in order to debug the construction/destruction
#define JSI_DEBUG_ALLOCATIONS 0

namespace audioapi {

#if JSI_DEBUG_ALLOCATIONS
int objCounter = 0;
std::vector<HostObject *> objects;
#endif

HostObject::HostObject() {
  getters_ = std::make_unique<
      std::unordered_map<std::string, jsi::Value (HostObject::*)(jsi::Runtime &)>>();
  functions_ = std::make_unique<std::unordered_map<
      std::string,
      jsi::Value (HostObject::*)(
          jsi::Runtime &, const jsi::Value &, const jsi::Value *, size_t)>>();
  setters_ = std::make_unique<
      std::unordered_map<std::string, void (HostObject::*)(jsi::Runtime &, const jsi::Value &)>>();

#if JSI_DEBUG_ALLOCATIONS
  objects.push_back(this);
  objCounter++;
#endif
}

HostObject::HostObject(HostObject &&other) noexcept
    : getters_(std::move(other.getters_)),
      functions_(std::move(other.functions_)),
      setters_(std::move(other.setters_)) {
#if JSI_DEBUG_ALLOCATIONS
  auto it = std::find(objects.begin(), objects.end(), &other);
  if (it != objects.end()) {
    objects.erase(it);
  }
  objects.push_back(this);
#endif
}

HostObject &HostObject::operator=(HostObject &&other) noexcept {
  if (this != &other) {
    getters_ = std::move(other.getters_);
    functions_ = std::move(other.functions_);
    setters_ = std::move(other.setters_);

#if JSI_DEBUG_ALLOCATIONS
    auto it = std::find(objects.begin(), objects.end(), &other);
    if (it != objects.end()) {
      objects.erase(it);
    }
    objects.push_back(this);
#endif
  }
  return *this;
}

HostObject::~HostObject() {
#if JSI_DEBUG_ALLOCATIONS
  auto it = std::find(objects.begin(), objects.end(), this);
  if (it != objects.end()) {
    objects.erase(it);
    objCounter--;
  }
#endif
}

std::vector<jsi::PropNameID> HostObject::getPropertyNames(jsi::Runtime &rt) {
  std::vector<jsi::PropNameID> propertyNames;
  propertyNames.reserve(getters_->size() + functions_->size() + setters_->size());

  for (const auto &it : *getters_) {
    propertyNames.push_back(jsi::PropNameID::forUtf8(rt, it.first));
  }

  for (const auto &it : *functions_) {
    propertyNames.push_back(jsi::PropNameID::forAscii(rt, it.first));
  }

  for (const auto &it : *setters_) {
    propertyNames.push_back(jsi::PropNameID::forAscii(rt, it.first));
  }

  return propertyNames;
}

jsi::Value HostObject::get(jsi::Runtime &runtime, const jsi::PropNameID &name) {
  auto nameAsString = name.utf8(runtime);
  {
    std::scoped_lock lock(hostFunctionCacheMutex_);
    auto &cache = hostFunctionCache_[&runtime];
    if (auto cached = cache.find(nameAsString); cached != cache.end()) {
      if (auto *cachedFunction = cached->second.get()) {
        return {runtime, *cachedFunction};
      }
    }
  }

  auto getter = getters_->find(nameAsString);
  if (getter != getters_->end()) {
    auto dispatcher = std::bind(getter->second, this, std::placeholders::_1);

    return dispatcher(runtime);
  }

  auto function = functions_->find(nameAsString);
  if (function != functions_->end()) {
    auto dispatcher = std::bind(
        function->second,
        reinterpret_cast<HostObject *>(this),
        std::placeholders::_1,
        std::placeholders::_2,
        std::placeholders::_3,
        std::placeholders::_4);

    auto hostFunction = jsi::Function::createFromHostFunction(runtime, name, 0, dispatcher);
    jsi::Value result(runtime, hostFunction);
    std::scoped_lock lock(hostFunctionCacheMutex_);
    hostFunctionCache_[&runtime].insert_or_assign(
        nameAsString, RuntimeBound<jsi::Function>(runtime, std::move(hostFunction)));
    return result;
  }

  return jsi::Value::undefined();
}

void HostObject::set(jsi::Runtime &runtime, const jsi::PropNameID &name, const jsi::Value &value) {
  auto nameAsString = name.utf8(runtime);

  auto setter = setters_->find(nameAsString);

  if (setter != setters_->end()) {
    auto dispatcher = std::bind(setter->second, this, std::placeholders::_1, std::placeholders::_2);

    return dispatcher(runtime, value);
  }
}
} // namespace audioapi
