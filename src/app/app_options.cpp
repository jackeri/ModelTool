#include "app_options.h"
#include "biped_pose.h"

namespace mt {

	namespace {
		int parseInt(const std::string &text, const std::string &option)
		{
			try
			{
				size_t used = 0;
				const int value = std::stoi(text, &used);
				if (used == text.size())
				{
					return value;
				}
			}
			catch (const std::exception &)
			{}
			throw mt_ex("Invalid number for " + option + ": " + text);
		}
	}

	AppOptions AppOptions::parse(int argc, char *argv[])
	{
		AppOptions options;

		for (int i = 1; i < argc; i++)
		{
			std::string arg = argv[i];
			auto value = [&]() -> std::string {
				if (i + 1 >= argc)
				{
					throw mt_ex("Missing value for " + arg);
				}
				return argv[++i];
			};

			if (arg == "--base")
			{
				options.basePaths.push_back(value());
			}
			else if (arg == "--model")
			{
				options.model = value();
			}
			else if (arg == "--animation")
			{
				options.animations.push_back(value());
			}
			else if (arg == "--skin")
			{
				options.skin = value();
			}
			else if (arg == "--attach")
			{
				options.attachments.push_back(value());
				if (options.attachments.back().find('=') == std::string::npos)
				{
					throw mt_ex("Invalid attachment, expected tag=file: " + options.attachments.back());
				}
			}
			else if (arg == "--sequence")
			{
				options.sequences.push_back(value());
			}
			else if (arg == "--hitboxes")
			{
				options.hitboxes = value();
			}
			else if (arg == "--frame")
			{
				options.frame = parseInt(value(), arg);
			}
			else if (arg == "--screenshot")
			{
				options.screenshot = value();
			}
			else if (arg == "--export")
			{
				options.exports.push_back(value());
			}
			else if (arg == "--frames")
			{
				const std::string frames = value();
				if (frames.find(':') != std::string::npos)
				{
					throw mt_ex("--frames is the number of window frames to run; for a frame range of an export use "
								"mt convert --frames first:last");
				}
				options.frames = parseInt(frames, arg);
			}
			else if (arg == "--ui")
			{
				options.screenshotUi = true;
			}
			else if (arg == "--size")
			{
				std::string size = value();
				auto x = size.find('x');
				if (x == std::string::npos)
				{
					throw mt_ex("Invalid size, expected WxH: " + size);
				}
				options.width = parseInt(size.substr(0, x), arg);
				options.height = parseInt(size.substr(x + 1), arg);
			}
			else if (arg == "--sky")
			{
				options.sky = value();
			}
			else if (arg == "--gradient")
			{
				options.gradient = value();
			}
			else if (arg == "--camera")
			{
				options.camera = value();
			}
			else if (arg == "--ortho")
			{
				options.orthographic = true;
			}
			else if (arg == "--pose")
			{
				const std::string pose = value();
				if (!model::skeletal::parseBipedPose(pose, options.poseArmAngle))
				{
					throw mt_ex("Invalid pose, expected t, a or a:degrees: " + pose);
				}
				options.pose = true;
			}
			else if (arg == "--view")
			{
				std::stringstream list(value());
				for (std::string item; std::getline(list, item, ',');)
				{
					options.view.push_back(item);
				}
			}
			else
			{
				throw mt_ex("Unknown argument: " + arg + "\n" + usage());
			}
		}

		return options;
	}

	std::string AppOptions::usage()
	{
		return "Usage: ModelTool [--base folder]... [--model path] [--animation path]... [--hitboxes file] [--frame n]\n"
			   "                 [--skin name] [--attach tag=file]... [--sequence name]...\n"
			   "                 [--view "
			   "wireframe,notextures,alpha,noshaders,twosided,flat,measure,metric,imperial,nogrid,bounds,nohitboxes,tags,skeleton,normals,"
			   "dynamiclod]\n"
			   "                 [--sky name | --gradient r,g,b] [--camera front|back|left|right|top|bottom|yaw,pitch] [--ortho]\n"
			   "                 [--pose t|a[:degrees]] [--export out.ext]... [--screenshot out.png [--ui]] [--size WxH]\n"
			   "                 [--frames n]\n"
			   "--export and --screenshot run without a window and exit. --frames n closes the window after n frames.";
	}
}
