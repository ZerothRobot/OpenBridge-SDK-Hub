#include "run_context.hpp"
namespace {
volatile std::sig_atomic_t stopped=0;
void stop(int signal) { stopped=signal; }
}
RunContext::RunContext() {
    stopped=0;
    struct sigaction action{};action.sa_handler=stop;sigemptyset(&action.sa_mask);
    sigaction(SIGINT,&action,&interrupt_);sigaction(SIGTERM,&action,&terminate_);
}
void RunContext::limit(double seconds) {
    end_=seconds>0?std::chrono::steady_clock::now()+std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(seconds)):
        std::chrono::steady_clock::time_point::max();
}
RunContext::~RunContext() {
    sigaction(SIGINT,&interrupt_,nullptr);sigaction(SIGTERM,&terminate_,nullptr);
}
bool RunContext::running() const {return !stopped && std::chrono::steady_clock::now()<end_;}
