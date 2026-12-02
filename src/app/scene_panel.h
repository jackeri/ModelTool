#pragma once

#include "measure.h"

#include "mt.h"
#include "camera.h"
#include "renderer.h"
#include "framebuffer.h"
#include "posed_model.h"
#include "pose_edit.h"

namespace mt {

	/*! Scene panel which hold the actual 3d view */
	/*! What the edit gizmo works on, for its toolbar */
	enum class EditKind
	{
		Tag,	  ///< a skeletal model tag
		MorphTag, ///< a morph model tag (the "all frames" option)
		Hitbox,	  ///< a hitbox (it can be scaled)
		Bone	  ///< a bone posed in the current frame (frame range options)
	};

	class ScenePanel {
	  public:
		ScenePanel();

		~ScenePanel();

		/**
		 * Render the scene panel and handle input
		 */
		void render();

		/**
		 * Render the scene into the panel's framebuffer without the UI
		 * @param width width in pixels
		 * @param height height in pixels
		 */
		void renderScene(int width, int height);

		/**
		 * Save the last rendered scene as a PNG
		 * @param path output path
		 * @return true if the image was written
		 */
		bool saveImage(const std::string &path);

		/**
		 * Write RGBA pixels (OpenGL row order, bottom up) as a PNG
		 */
		static bool writePng(const std::string &path, int width, int height, const std::vector<byte> &pixels);

		/**
		 * @return camera of the scene
		 */
		Camera &getCamera()
		{
			return camera;
		}

	  private:
		/**
		 * Handle the mouse in the scene (rotate, pan and zoom)
		 */
		void handleInput();

		/**
		 * Sizes of the grid steps and the overlays (tag axes, normals) from the model over all its frames (the stored
		 * frame bounds), so they stay the same while the model animates
		 * @param poseBounds scene bounds of the current pose, used when the model has no frame bounds
		 * @param poseLocal model space bounds of the current pose, used when the model has no frame bounds
		 */
		void updateStableSizes(const Bounds &poseBounds, const Bounds &poseLocal);

		/**
		 * Draw the tag names on top of the scene image
		 * @param origin screen position of the scene image
		 */
		void drawLabels(const ImVec2 &origin);

		/**
		 * Width, depth and height values next to their measurement lines
		 * @param origin top left corner of the scene image on the screen
		 */
		void drawMeasurementLabels(const ImVec2 &origin);

		/**
		 * Draw the orientation gizmo in the top right corner of the scene: the world axes as the camera sees them
		 * (idTech: +X forward, +Y left, +Z up). Clicking an axis looks from that side
		 * @param origin screen position of the scene image
		 */
		void drawGizmo(const ImVec2 &origin);

		/**
		 * Draw the move / rotate gizmo of the selected tag or hitbox and apply its changes to the model
		 * @param origin screen position of the scene image
		 */
		void drawEditGizmo(const ImVec2 &origin);

		/**
		 * Draw the gizmo toolbar (move / rotate, local / world) in the top left corner of the scene
		 * @param origin screen position of the scene image
		 * @param label what is edited
		 * @param morphTag a morph model tag is edited (it has the "all frames" option)
		 * @param canScale a hitbox is edited (it can be scaled)
		 */
		void drawEditToolbar(const ImVec2 &origin, const std::string &label, EditKind kind);

		/**
		 * Frames a bone pose change goes to, from the view settings
		 * @param frame the shown frame
		 * @return the range with its easing
		 */
		[[nodiscard]] model::skeletal::FrameRange poseFrames(int frame) const;

		/**
		 * Select the bone whose joint is under the mouse (the skeleton must be drawn)
		 * @param origin screen position of the scene image
		 */
		void pickBone(const ImVec2 &origin);

		glm::ivec2 size{};								   ///< Framebuffer size in pixels
		glm::vec2 viewSize{};							   ///< Size of the scene image in the window (smaller than size on HiDPI screens)
		Camera camera;									   ///< Camera instance which is used in the scene panel
		Ref<Framebuffer> fbo;							   ///< Frame buffer for 3d view drawing
		Ref<Renderer> renderer;							   ///< Renderer which is used for the 3d view
		model::PosedModel posed{};						   ///< model pose of the last frame
		glm::mat4 modelMatrix{1.0f};					   ///< model transform of the last frame
		std::vector<model::PosedModel> posedAttachments{}; ///< attached models of the last frame
		std::vector<glm::mat4> attachmentMatrices{};	   ///< scene matrices of the attached models
		std::vector<model::DimensionLine> measurements{};  ///< width, depth and height of the whole model of the last frame
		model::Hitbox scaleStart{};						   ///< the edited hitbox when the scale drag started
		float gridSize = 120.0f;						   ///< size the grid steps follow, kept while the model animates
		float overlaySize = 1.0f;						   ///< model size the overlays follow (tag axes, normals)
		const Model *stableModel = nullptr;				   ///< model the sizes were taken from
		int stableFrames = -1;							   ///< frame count of that model
		glm::mat4 stableTransform{1.0f};				   ///< transform of that model
		bool posing = false;							   ///< a bone pose drag is going on
		std::vector<model::skeletal::Joint> poseStart{};   ///< the bones when the pose drag started
		Point poseStartPoint{};							   ///< the posed bone when the pose drag started
		model::skeletal::FrameRange poseRange{};		   ///< frames the pose drag changes
		ImVec2 lastOrigin{};							   ///< screen position of the scene image
		bool gizmoDrag = false;							   ///< the mouse button went down on the edit gizmo, the camera does not move
		bool sceneHovered = false;						   ///< state flag for mouse hover scene panel
	};
}
