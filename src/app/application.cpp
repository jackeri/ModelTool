#include "application.h"
#include "state.h"

namespace mt {

	Application::Application(const std::string &title, AppOptions appOptions) : options(std::move(appOptions))
	{
		// Init the application state structure
		singleton<State>();

		window = make_ref<GLWindow>(title, options);
	}

	Application::~Application()
	{
		if (this->window)
		{
			window->destroy();
		}

		singleton<State>().clear();
	}

	bool Application::init()
	{
		return window->init();
	}

	void Application::loop()
	{
		window->loop();
	}

	int Application::run()
	{
		if (!options.screenshot.empty())
		{
			return window->screenshot() && !window->failed() ? EXIT_SUCCESS : EXIT_FAILURE;
		}
		if (!options.exports.empty())
		{
			// The exports were written while the options were applied, no window
			return window->failed() ? EXIT_FAILURE : EXIT_SUCCESS;
		}

		loop();
		return EXIT_SUCCESS;
	}
}