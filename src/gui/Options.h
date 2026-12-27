// Options.h
#pragma once
#include <string>
#include <vector>

namespace brd {
class IOption {
public:
  virtual void record() = 0;
  virtual bool isChanged() = 0;
};

template <typename T> class Option : public IOption {
public:
  Option() {}
  Option(const T &value) : value(value), prevValue(value) {}
  virtual void record() override { prevValue = value; }
  virtual bool isChanged() override { return value != prevValue; }
  T &get() { return value; }
  const T &get() const { return value; }
  void set(const T &value) { this->value = value; }
  T *ptr() { return &this->value; }
  const T *ptr() const { return &this->value; }
  operator T() { return value; }
  Option<T> &operator=(const T &value) {
    this->value = value;
    return *this;
  }

private:
  T value;
  T prevValue;
};

namespace Options {
  extern Option<bool> showImGui;
  extern Option<float> fontSize;
  extern Option<int> uiKey;
  extern Option<bool> showGameData;

  extern std::string optionsDir;
  extern std::string optionsFile;

  bool init();
  bool load();
  bool save();
  void record();
  bool isDirty();
} // namespace Options
} // namespace brd
