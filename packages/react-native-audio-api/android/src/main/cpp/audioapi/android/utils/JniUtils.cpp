#include <audioapi/android/utils/JniUtils.h>

#include <optional>
#include <string>

namespace audioapi::android::jni_utils {

std::string messageOf(const facebook::jni::JniException &exception) {
  auto message = exception.getThrowable()->getMessage();
  return message ? message->toStdString() : exception.what();
}

facebook::jni::local_ref<jstring> optionalJString(const std::optional<std::string> &value) {
  if (!value.has_value()) {
    return nullptr;
  }
  return facebook::jni::make_jstring(*value);
}

} // namespace audioapi::android::jni_utils
