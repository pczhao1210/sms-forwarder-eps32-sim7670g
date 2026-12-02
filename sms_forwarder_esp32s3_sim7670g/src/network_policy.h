#ifndef NETWORK_POLICY_H
#define NETWORK_POLICY_H

#include <string_view>

enum DataPolicy {
  DATA_POLICY_ALWAYS_OFF = 0,
  DATA_POLICY_ROAMING_ONLY = 1,
  DATA_POLICY_ALWAYS_ON = 2
};

enum class ObservedDataState { Unknown, Off, On };

inline ObservedDataState observedDataState(bool sawOn, bool sawOff) {
  if (sawOn == sawOff) return ObservedDataState::Unknown;
  return sawOn ? ObservedDataState::On : ObservedDataState::Off;
}

enum class DataQuery { Attachment, Cid1 };

// Parse only complete fields in a response whose terminal OK was checked by
// the UART owner. Other contexts and malformed or conflicting states are not evidence.
inline ObservedDataState parseDataObservation(std::string_view response, DataQuery query) {
  auto trim = [](std::string_view value) {
    size_t first = value.find_first_not_of(" \t");
    return first == value.npos ? std::string_view{} : value.substr(first, value.find_last_not_of(" \t") - first + 1);
  };
  std::string_view prefix = query == DataQuery::Attachment ? "+CGATT:" : "+CGACT:";
  bool on = false, off = false;
  while (!response.empty()) {
    size_t end = response.find_first_of("\r\n");
    auto line = trim(response.substr(0, end));
    response.remove_prefix(end == response.npos ? response.size() : end + 1);
    if (line.substr(0, prefix.size()) != prefix) continue;
    line.remove_prefix(prefix.size());
    if (query == DataQuery::Cid1) {
      size_t comma = line.find(',');
      if (comma == line.npos || trim(line.substr(0, comma)) != "1") continue;
      line.remove_prefix(comma + 1);
    }
    line = trim(line);
    if (line == "1") on = true;
    else if (line == "0") off = true;
    else return ObservedDataState::Unknown;
  }
  return observedDataState(on, off);
}

inline bool dataTransitionConfirmed(bool enable, ObservedDataState attached, ObservedDataState active) {
  return enable ? attached == ObservedDataState::On && active == ObservedDataState::On
                : attached == ObservedDataState::Off || active == ObservedDataState::Off;
}

inline bool dataPolicyAllowsActivation(int policy, bool registered, bool roaming, bool autoDisableRoaming, bool allowRoaming) {
  if (!registered || policy == DATA_POLICY_ALWAYS_OFF) return false;
  if (roaming && autoDisableRoaming && !allowRoaming) return false;
  if (policy == DATA_POLICY_ALWAYS_ON) return true;
  return !roaming || allowRoaming;
}

#endif
