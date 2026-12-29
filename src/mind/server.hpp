// The decision model behind a server: llama-server of SenseNova-Decision, or anything that answers POST /v1/systemone as it does. tools/model/build makes one.
// Its lanes answer several questions in one pass, so the requests of all actors go out at once, each on a connection of its own.
#pragma once
#include "mind.hpp"

namespace mind {
struct Service {
    std::string address;                            // a Unix socket, "/run/user/1000/decision.sock", or "host:port"
    int connections = 4;                            // requests under way at a time
    int patience = 20000;                           // milliseconds for an answer; after that the priors decide
    // Started here if nobody answers there, and stopped with the last user of this object. Empty: only connect.
    std::vector<std::string> command;               // {"llama-server", "-m", "model.gguf", "--host", "/run/user/1000/decision.sock", "--parallel", "8"}
    int start = 60000;                              // milliseconds it may take to load
};
std::shared_ptr<Model> serve(Service s);            // null where there are no sockets (a browser)

std::string body(const Request& r);                 // what is sent, as JSON
bool read(const std::string& json, const Request& r, Reply& out);           // and what comes back; false: Reply::fault says why
}  // namespace mind
