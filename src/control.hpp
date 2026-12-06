#pragma once
#include <obs.h>
#include <string>
namespace mk {
struct Snapshot {bool exists=false,running=false,busy=false;std::string status,ranks,image,course;unsigned sent=0;};
Snapshot snapshot(obs_source_t* filter);
void start(obs_source_t* filter);
void stop(obs_source_t* filter);
bool capture(obs_source_t* filter);
void setup_dock();
void shutdown_dock();
}
