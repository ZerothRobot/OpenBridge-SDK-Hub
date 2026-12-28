#include "application.hpp"
#include "open_bridge/sdk.hpp"
#include "options.hpp"
#include "run_walk.hpp"
#include "vexis/base/rate.h"
#include <iostream>

int main(int argc, char** argv) {
    try {
        const auto options = AppOptions::parse(argc, argv);
        RunContext context;
        open_bridge::sdk::Options connection;
        connection.config = options.config;
        connection.topic_namespace = options.topic_namespace;
        connection.interfaces = options.interfaces;
        connection.mode = options.mode;
        open_bridge::sdk::Robot robot(connection);

        const auto wait = [&] {
            context.limit(options.duration);
            Rate timer(50);
            while (context.running() && timer.WaitNext()) {
                robot.rethrow_if_failed();
            }
        };
        if (options.walk) {
            run_walk(robot, options, wait);
        } else {
            Application(robot, options).run(context);
        }
    } catch (const std::exception& e) {
        std::cerr << "deploy: " << e.what() << '\n';
        return 1;
    }
}
