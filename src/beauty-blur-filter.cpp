#include <obs-module.h>
#include <graphics/vec2.h>
#include <graphics/vec4.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "portrait-segmenter.hpp"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("obs-beauty-blur", "en-US")

enum BlurMode {
	BLUR_MODE_OFF = 0,
	BLUR_MODE_AI = 1,
	BLUR_MODE_RADIAL = 2,
	BLUR_MODE_FULL = 3,
};

enum StylePreset {
	STYLE_CUSTOM = 0,
	STYLE_NATURAL = 1,
	STYLE_SONY_COOL = 2,
	STYLE_WARM_FILMIC = 3,
	STYLE_CREAMY = 4,
};

struct beauty_blur_data {
	obs_source_t *context = nullptr;

	// Beauty effect & params
	gs_effect_t *beauty_effect = nullptr;
	gs_eparam_t *param_beauty_texel_size = nullptr;
	gs_eparam_t *param_beauty_enabled = nullptr;
	gs_eparam_t *param_beauty_has_mask = nullptr;
	gs_eparam_t *param_beauty_mask_image = nullptr;
	gs_eparam_t *param_smooth_strength = nullptr;
	gs_eparam_t *param_skin_texture = nullptr;
	gs_eparam_t *param_whiten_strength = nullptr;
	gs_eparam_t *param_rosy_strength = nullptr;
	gs_eparam_t *param_sharpen_strength = nullptr;

	// Blur + Style + Color Grading effect & params
	gs_effect_t *blur_effect = nullptr;
	gs_eparam_t *param_blur_image = nullptr;
	gs_eparam_t *param_blur_blurred_image = nullptr;
	gs_eparam_t *param_blur_mask_image = nullptr;
	gs_eparam_t *param_blur_texel_size = nullptr;
	gs_eparam_t *param_blur_dir = nullptr;
	gs_eparam_t *param_blur_radius = nullptr;
	gs_eparam_t *param_mask_texel_size = nullptr;
	gs_eparam_t *param_mask_threshold = nullptr;
	gs_eparam_t *param_mask_feather = nullptr;
	gs_eparam_t *param_focus_center = nullptr;
	gs_eparam_t *param_focus_radius = nullptr;
	gs_eparam_t *param_focus_softness = nullptr;
	gs_eparam_t *param_aspect_ratio = nullptr;

	gs_eparam_t *param_style_preset = nullptr;
	gs_eparam_t *param_bloom_strength = nullptr;
	gs_eparam_t *param_vignette_strength = nullptr;
	gs_eparam_t *param_bokeh_strength = nullptr;

	gs_eparam_t *param_color_enabled = nullptr;
	gs_eparam_t *param_exposure_ev = nullptr;
	gs_eparam_t *param_contrast_amt = nullptr;
	gs_eparam_t *param_shadows_amt = nullptr;
	gs_eparam_t *param_highlights_amt = nullptr;
	gs_eparam_t *param_temperature_amt = nullptr;
	gs_eparam_t *param_tint_amt = nullptr;
	gs_eparam_t *param_saturation_amt = nullptr;
	gs_eparam_t *param_deyellow_amt = nullptr;

	// Render targets
	gs_texrender_t *beauty_texrender = nullptr;
	gs_texrender_t *blur_texrender_a = nullptr;
	gs_texrender_t *blur_texrender_b = nullptr;
	gs_texrender_t *ai_texrender = nullptr;
	gs_stagesurf_t *ai_stagesurface[2] = {nullptr, nullptr};
	bool ai_stage_ready[2] = {false, false};
	int ai_stage_idx = 0;
	int ai_stage_w = 0;
	int ai_stage_h = 0;
	uint64_t frame_counter = 0;

	gs_texture_t *mask_texture = nullptr;
	int mask_tex_w = 0;
	int mask_tex_h = 0;
	uint64_t mask_version = 0;
	std::vector<uint8_t> mask_upload_buf;

	// AI portrait segmenter
	PortraitSegmenter segmenter;

	// Beauty settings
	bool beauty_enabled = true;
	float smooth_strength = 0.65f;
	float skin_texture = 0.28f;
	float whiten_strength = 0.25f;
	float rosy_strength = 0.15f;
	float sharpen_strength = 0.28f;

	// Style & texture settings
	int style_preset = STYLE_NATURAL;
	float bloom_strength = 0.18f;
	float vignette_strength = 0.15f;
	float bokeh_strength = 0.30f;

	// Color grading settings
	bool color_enabled = true;
	float exposure_ev = 0.0f;
	float contrast_amt = 0.10f;
	float shadows_amt = 0.12f;
	float highlights_amt = -0.10f;
	float temperature_amt = 0.0f;
	float tint_amt = 0.0f;
	float saturation_amt = 0.05f;
	float deyellow_amt = 0.20f;

	// Blur settings
	int blur_mode = BLUR_MODE_AI;
	float blur_strength = 0.55f;
	float mask_threshold = 0.50f;
	float mask_feather = 0.12f;
	float mask_temporal = 0.55f;
	float focus_radius = 0.35f;
	float focus_softness = 0.25f;
};

static const char *beauty_blur_get_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return obs_module_text("FilterName");
}

static void beauty_blur_defaults(obs_data_t *settings)
{
	// Beauty
	obs_data_set_default_bool(settings, "beauty_enabled", true);
	obs_data_set_default_double(settings, "smooth_strength", 65.0);
	obs_data_set_default_double(settings, "skin_texture", 28.0);
	obs_data_set_default_double(settings, "whiten_strength", 25.0);
	obs_data_set_default_double(settings, "rosy_strength", 15.0);
	obs_data_set_default_double(settings, "sharpen_strength", 28.0);

	// Style & Texture
	obs_data_set_default_int(settings, "style_preset", STYLE_NATURAL);
	obs_data_set_default_double(settings, "bloom_strength", 18.0);
	obs_data_set_default_double(settings, "vignette_strength", 15.0);
	obs_data_set_default_double(settings, "bokeh_strength", 30.0);

	// Color Grading
	obs_data_set_default_bool(settings, "color_enabled", true);
	obs_data_set_default_double(settings, "exposure_ev", 0.0);
	obs_data_set_default_double(settings, "contrast_amt", 10.0);
	obs_data_set_default_double(settings, "shadows_amt", 12.0);
	obs_data_set_default_double(settings, "highlights_amt", -10.0);
	obs_data_set_default_double(settings, "temperature_amt", 0.0);
	obs_data_set_default_double(settings, "tint_amt", 0.0);
	obs_data_set_default_double(settings, "saturation_amt", 5.0);
	obs_data_set_default_double(settings, "deyellow_amt", 20.0);

	// Blur
	obs_data_set_default_int(settings, "blur_mode", BLUR_MODE_AI);
	obs_data_set_default_double(settings, "blur_strength", 55.0);
	obs_data_set_default_double(settings, "mask_threshold", 50.0);
	obs_data_set_default_double(settings, "mask_feather", 12.0);
	obs_data_set_default_double(settings, "mask_temporal", 25.0);
	obs_data_set_default_double(settings, "focus_radius", 35.0);
	obs_data_set_default_double(settings, "focus_softness", 25.0);
}

static bool blur_mode_modified(obs_properties_t *props, obs_property_t *p, obs_data_t *settings)
{
	UNUSED_PARAMETER(p);
	int mode = static_cast<int>(obs_data_get_int(settings, "blur_mode"));

	auto set_vis = [&](const char *name, bool vis) {
		obs_property_t *prop = obs_properties_get(props, name);
		if (prop)
			obs_property_set_visible(prop, vis);
	};

	set_vis("blur_strength", mode != BLUR_MODE_OFF);
	set_vis("mask_threshold", mode == BLUR_MODE_AI);
	set_vis("mask_feather", mode == BLUR_MODE_AI);
	set_vis("mask_temporal", mode == BLUR_MODE_AI);
	set_vis("focus_radius", mode == BLUR_MODE_RADIAL);
	set_vis("focus_softness", mode == BLUR_MODE_RADIAL);
	return true;
}

static obs_properties_t *beauty_blur_properties(void *data)
{
	UNUSED_PARAMETER(data);
	obs_properties_t *props = obs_properties_create();

	// 1. Beauty group
	obs_properties_t *beauty_group = obs_properties_create();
	obs_properties_add_bool(beauty_group, "beauty_enabled", obs_module_text("BeautyEnabled"));
	obs_properties_add_float_slider(beauty_group, "smooth_strength",
					obs_module_text("SmoothStrength"), 0.0, 100.0, 1.0);
	obs_properties_add_float_slider(beauty_group, "skin_texture",
					obs_module_text("SkinTexture"), 0.0, 100.0, 1.0);
	obs_properties_add_float_slider(beauty_group, "whiten_strength",
					obs_module_text("WhitenStrength"), 0.0, 100.0, 1.0);
	obs_properties_add_float_slider(beauty_group, "rosy_strength",
					obs_module_text("RosyStrength"), 0.0, 100.0, 1.0);
	obs_properties_add_float_slider(beauty_group, "sharpen_strength",
					obs_module_text("SharpenStrength"), 0.0, 100.0, 1.0);
	obs_properties_add_group(props, "beauty_group", obs_module_text("BeautyGroup"),
				 OBS_GROUP_NORMAL, beauty_group);

	// 2. Cinematic Texture & Style group
	obs_properties_t *style_group = obs_properties_create();
	obs_property_t *preset_list = obs_properties_add_list(
		style_group, "style_preset", obs_module_text("StylePreset"), OBS_COMBO_TYPE_LIST,
		OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(preset_list, obs_module_text("StylePreset.Custom"), STYLE_CUSTOM);
	obs_property_list_add_int(preset_list, obs_module_text("StylePreset.Natural"), STYLE_NATURAL);
	obs_property_list_add_int(preset_list, obs_module_text("StylePreset.SonyCool"), STYLE_SONY_COOL);
	obs_property_list_add_int(preset_list, obs_module_text("StylePreset.WarmFilmic"), STYLE_WARM_FILMIC);
	obs_property_list_add_int(preset_list, obs_module_text("StylePreset.Creamy"), STYLE_CREAMY);

	obs_properties_add_float_slider(style_group, "bloom_strength",
					obs_module_text("BloomStrength"), 0.0, 100.0, 1.0);
	obs_properties_add_float_slider(style_group, "vignette_strength",
					obs_module_text("VignetteStrength"), 0.0, 100.0, 1.0);
	obs_properties_add_float_slider(style_group, "bokeh_strength",
					obs_module_text("BokehStrength"), 0.0, 100.0, 1.0);
	obs_properties_add_group(props, "style_group", obs_module_text("StyleGroup"),
				 OBS_GROUP_NORMAL, style_group);

	// 3. Color Grading group
	obs_properties_t *color_group = obs_properties_create();
	obs_properties_add_bool(color_group, "color_enabled", obs_module_text("ColorEnabled"));
	obs_properties_add_float_slider(color_group, "exposure_ev",
					obs_module_text("Exposure"), -100.0, 100.0, 1.0);
	obs_properties_add_float_slider(color_group, "contrast_amt",
					obs_module_text("Contrast"), -50.0, 100.0, 1.0);
	obs_properties_add_float_slider(color_group, "shadows_amt",
					obs_module_text("Shadows"), -50.0, 100.0, 1.0);
	obs_properties_add_float_slider(color_group, "highlights_amt",
					obs_module_text("Highlights"), -100.0, 50.0, 1.0);
	obs_properties_add_float_slider(color_group, "temperature_amt",
					obs_module_text("Temperature"), -100.0, 100.0, 1.0);
	obs_properties_add_float_slider(color_group, "tint_amt",
					obs_module_text("Tint"), -100.0, 100.0, 1.0);
	obs_properties_add_float_slider(color_group, "saturation_amt",
					obs_module_text("Saturation"), -100.0, 100.0, 1.0);
	obs_properties_add_float_slider(color_group, "deyellow_amt",
					obs_module_text("DeYellow"), 0.0, 100.0, 1.0);
	obs_properties_add_group(props, "color_group", obs_module_text("ColorGroup"),
				 OBS_GROUP_NORMAL, color_group);

	// 4. Blur group
	obs_properties_t *blur_group = obs_properties_create();
	obs_property_t *mode_list = obs_properties_add_list(
		blur_group, "blur_mode", obs_module_text("BlurMode"), OBS_COMBO_TYPE_LIST,
		OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(mode_list, obs_module_text("BlurMode.Off"), BLUR_MODE_OFF);
	obs_property_list_add_int(mode_list, obs_module_text("BlurMode.AI"), BLUR_MODE_AI);
	obs_property_list_add_int(mode_list, obs_module_text("BlurMode.Radial"), BLUR_MODE_RADIAL);
	obs_property_list_add_int(mode_list, obs_module_text("BlurMode.Full"), BLUR_MODE_FULL);
	obs_property_set_modified_callback(mode_list, blur_mode_modified);

	obs_properties_add_float_slider(blur_group, "blur_strength",
					obs_module_text("BlurStrength"), 0.0, 100.0, 1.0);
	obs_properties_add_float_slider(blur_group, "mask_threshold",
					obs_module_text("MaskThreshold"), 10.0, 90.0, 1.0);
	obs_properties_add_float_slider(blur_group, "mask_feather",
					obs_module_text("MaskFeather"), 1.0, 40.0, 1.0);
	obs_properties_add_float_slider(blur_group, "mask_temporal",
					obs_module_text("MaskTemporal"), 0.0, 90.0, 1.0);
	obs_properties_add_float_slider(blur_group, "focus_radius",
					obs_module_text("FocusRadius"), 10.0, 80.0, 1.0);
	obs_properties_add_float_slider(blur_group, "focus_softness",
					obs_module_text("FocusSoftness"), 5.0, 60.0, 1.0);
	obs_properties_add_group(props, "blur_group", obs_module_text("BlurGroup"),
				 OBS_GROUP_NORMAL, blur_group);

	return props;
}

static void beauty_blur_update(void *data, obs_data_t *settings)
{
	auto *filter = static_cast<beauty_blur_data *>(data);

	filter->beauty_enabled = obs_data_get_bool(settings, "beauty_enabled");
	filter->smooth_strength = static_cast<float>(obs_data_get_double(settings, "smooth_strength") / 100.0);
	filter->skin_texture = static_cast<float>(obs_data_get_double(settings, "skin_texture") / 100.0);
	filter->whiten_strength = static_cast<float>(obs_data_get_double(settings, "whiten_strength") / 100.0);
	filter->rosy_strength = static_cast<float>(obs_data_get_double(settings, "rosy_strength") / 100.0);
	filter->sharpen_strength = static_cast<float>(obs_data_get_double(settings, "sharpen_strength") / 100.0);

	filter->style_preset = static_cast<int>(obs_data_get_int(settings, "style_preset"));
	filter->bloom_strength = static_cast<float>(obs_data_get_double(settings, "bloom_strength") / 100.0);
	filter->vignette_strength = static_cast<float>(obs_data_get_double(settings, "vignette_strength") / 100.0);
	filter->bokeh_strength = static_cast<float>(obs_data_get_double(settings, "bokeh_strength") / 100.0);

	filter->color_enabled = obs_data_get_bool(settings, "color_enabled");
	filter->exposure_ev = static_cast<float>(obs_data_get_double(settings, "exposure_ev") / 100.0);
	filter->contrast_amt = static_cast<float>(obs_data_get_double(settings, "contrast_amt") / 100.0);
	filter->shadows_amt = static_cast<float>(obs_data_get_double(settings, "shadows_amt") / 100.0);
	filter->highlights_amt = static_cast<float>(obs_data_get_double(settings, "highlights_amt") / 100.0);
	filter->temperature_amt = static_cast<float>(obs_data_get_double(settings, "temperature_amt") / 100.0);
	filter->tint_amt = static_cast<float>(obs_data_get_double(settings, "tint_amt") / 100.0);
	filter->saturation_amt = static_cast<float>(obs_data_get_double(settings, "saturation_amt") / 100.0);
	filter->deyellow_amt = static_cast<float>(obs_data_get_double(settings, "deyellow_amt") / 100.0);

	filter->blur_mode = static_cast<int>(obs_data_get_int(settings, "blur_mode"));
	filter->blur_strength = static_cast<float>(obs_data_get_double(settings, "blur_strength") / 100.0);
	filter->mask_threshold = static_cast<float>(obs_data_get_double(settings, "mask_threshold") / 100.0);
	filter->mask_feather = static_cast<float>(obs_data_get_double(settings, "mask_feather") / 100.0);
	filter->mask_temporal = static_cast<float>(obs_data_get_double(settings, "mask_temporal") / 100.0);
	filter->focus_radius = static_cast<float>(obs_data_get_double(settings, "focus_radius") / 100.0);
	filter->focus_softness = static_cast<float>(obs_data_get_double(settings, "focus_softness") / 100.0);

	filter->segmenter.SetTemporalSmoothing(filter->mask_temporal);
}

static void *beauty_blur_create(obs_data_t *settings, obs_source_t *context)
{
	auto *filter = new beauty_blur_data();
	filter->context = context;

	obs_enter_graphics();

	char *beauty_path = obs_module_file("effects/beauty.effect");
	if (beauty_path) {
		filter->beauty_effect = gs_effect_create_from_file(beauty_path, nullptr);
		bfree(beauty_path);
	}
	if (filter->beauty_effect) {
		filter->param_beauty_texel_size = gs_effect_get_param_by_name(filter->beauty_effect, "texel_size");
		filter->param_beauty_enabled = gs_effect_get_param_by_name(filter->beauty_effect, "beauty_enabled");
		filter->param_beauty_has_mask = gs_effect_get_param_by_name(filter->beauty_effect, "has_mask");
		filter->param_beauty_mask_image = gs_effect_get_param_by_name(filter->beauty_effect, "mask_image");
		filter->param_smooth_strength = gs_effect_get_param_by_name(filter->beauty_effect, "smooth_strength");
		filter->param_skin_texture = gs_effect_get_param_by_name(filter->beauty_effect, "skin_texture");
		filter->param_whiten_strength = gs_effect_get_param_by_name(filter->beauty_effect, "whiten_strength");
		filter->param_rosy_strength = gs_effect_get_param_by_name(filter->beauty_effect, "rosy_strength");
		filter->param_sharpen_strength = gs_effect_get_param_by_name(filter->beauty_effect, "sharpen_strength");
	} else {
		blog(LOG_ERROR, "[obs-beauty-blur] Failed to load effects/beauty.effect");
	}

	char *blur_path = obs_module_file("effects/blur.effect");
	if (blur_path) {
		filter->blur_effect = gs_effect_create_from_file(blur_path, nullptr);
		bfree(blur_path);
	}
	if (filter->blur_effect) {
		filter->param_blur_image = gs_effect_get_param_by_name(filter->blur_effect, "image");
		filter->param_blur_blurred_image = gs_effect_get_param_by_name(filter->blur_effect, "blurred_image");
		filter->param_blur_mask_image = gs_effect_get_param_by_name(filter->blur_effect, "mask_image");
		filter->param_blur_texel_size = gs_effect_get_param_by_name(filter->blur_effect, "texel_size");
		filter->param_blur_dir = gs_effect_get_param_by_name(filter->blur_effect, "blur_dir");
		filter->param_blur_radius = gs_effect_get_param_by_name(filter->blur_effect, "blur_radius");
		filter->param_mask_texel_size = gs_effect_get_param_by_name(filter->blur_effect, "mask_texel_size");
		filter->param_mask_threshold = gs_effect_get_param_by_name(filter->blur_effect, "mask_threshold");
		filter->param_mask_feather = gs_effect_get_param_by_name(filter->blur_effect, "mask_feather");
		filter->param_focus_center = gs_effect_get_param_by_name(filter->blur_effect, "focus_center");
		filter->param_focus_radius = gs_effect_get_param_by_name(filter->blur_effect, "focus_radius");
		filter->param_focus_softness = gs_effect_get_param_by_name(filter->blur_effect, "focus_softness");
		filter->param_aspect_ratio = gs_effect_get_param_by_name(filter->blur_effect, "aspect_ratio");

		filter->param_style_preset = gs_effect_get_param_by_name(filter->blur_effect, "style_preset");
		filter->param_bloom_strength = gs_effect_get_param_by_name(filter->blur_effect, "bloom_strength");
		filter->param_vignette_strength = gs_effect_get_param_by_name(filter->blur_effect, "vignette_strength");
		filter->param_bokeh_strength = gs_effect_get_param_by_name(filter->blur_effect, "bokeh_strength");

		filter->param_color_enabled = gs_effect_get_param_by_name(filter->blur_effect, "color_enabled");
		filter->param_exposure_ev = gs_effect_get_param_by_name(filter->blur_effect, "exposure_ev");
		filter->param_contrast_amt = gs_effect_get_param_by_name(filter->blur_effect, "contrast_amt");
		filter->param_shadows_amt = gs_effect_get_param_by_name(filter->blur_effect, "shadows_amt");
		filter->param_highlights_amt = gs_effect_get_param_by_name(filter->blur_effect, "highlights_amt");
		filter->param_temperature_amt = gs_effect_get_param_by_name(filter->blur_effect, "temperature_amt");
		filter->param_tint_amt = gs_effect_get_param_by_name(filter->blur_effect, "tint_amt");
		filter->param_saturation_amt = gs_effect_get_param_by_name(filter->blur_effect, "saturation_amt");
		filter->param_deyellow_amt = gs_effect_get_param_by_name(filter->blur_effect, "deyellow_amt");
	} else {
		blog(LOG_ERROR, "[obs-beauty-blur] Failed to load effects/blur.effect");
	}

	filter->beauty_texrender = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	filter->blur_texrender_a = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	filter->blur_texrender_b = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	filter->ai_texrender = gs_texrender_create(GS_RGBA, GS_ZS_NONE);

	obs_leave_graphics();

	char *model_path = obs_module_file("models/selfie_segmentation.onnx");
	if (model_path) {
		filter->segmenter.Init(model_path);
		bfree(model_path);
	} else {
		blog(LOG_WARNING, "[obs-beauty-blur] models/selfie_segmentation.onnx not found.");
	}

	beauty_blur_update(filter, settings);
	return filter;
}

static void beauty_blur_destroy(void *data)
{
	auto *filter = static_cast<beauty_blur_data *>(data);
	filter->segmenter.Shutdown();

	obs_enter_graphics();
	if (filter->beauty_effect)
		gs_effect_destroy(filter->beauty_effect);
	if (filter->blur_effect)
		gs_effect_destroy(filter->blur_effect);
	if (filter->beauty_texrender)
		gs_texrender_destroy(filter->beauty_texrender);
	if (filter->blur_texrender_a)
		gs_texrender_destroy(filter->blur_texrender_a);
	if (filter->blur_texrender_b)
		gs_texrender_destroy(filter->blur_texrender_b);
	if (filter->ai_texrender)
		gs_texrender_destroy(filter->ai_texrender);
	for (int i = 0; i < 2; ++i) {
		if (filter->ai_stagesurface[i])
			gs_stagesurface_destroy(filter->ai_stagesurface[i]);
	}
	if (filter->mask_texture)
		gs_texture_destroy(filter->mask_texture);
	obs_leave_graphics();

	delete filter;
}

static void set_beauty_params(beauty_blur_data *filter, uint32_t width, uint32_t height)
{
	struct vec2 texel = {1.0f / static_cast<float>(width), 1.0f / static_cast<float>(height)};
	gs_effect_set_vec2(filter->param_beauty_texel_size, &texel);
	gs_effect_set_float(filter->param_beauty_enabled, filter->beauty_enabled ? 1.0f : 0.0f);
	if (filter->param_beauty_has_mask)
		gs_effect_set_float(filter->param_beauty_has_mask, filter->mask_texture ? 1.0f : 0.0f);
	if (filter->param_beauty_mask_image && filter->mask_texture)
		gs_effect_set_texture(filter->param_beauty_mask_image, filter->mask_texture);
	gs_effect_set_float(filter->param_smooth_strength, filter->smooth_strength);
	if (filter->param_skin_texture)
		gs_effect_set_float(filter->param_skin_texture, filter->skin_texture);
	gs_effect_set_float(filter->param_whiten_strength, filter->whiten_strength);
	gs_effect_set_float(filter->param_rosy_strength, filter->rosy_strength);
	gs_effect_set_float(filter->param_sharpen_strength, filter->sharpen_strength);
}

static void set_grading_params(beauty_blur_data *filter)
{
	gs_effect_set_float(filter->param_style_preset, static_cast<float>(filter->style_preset));
	gs_effect_set_float(filter->param_bloom_strength, filter->bloom_strength);
	gs_effect_set_float(filter->param_vignette_strength, filter->vignette_strength);
	gs_effect_set_float(filter->param_bokeh_strength, filter->bokeh_strength);

	gs_effect_set_float(filter->param_color_enabled, filter->color_enabled ? 1.0f : 0.0f);
	gs_effect_set_float(filter->param_exposure_ev, filter->exposure_ev);
	gs_effect_set_float(filter->param_contrast_amt, filter->contrast_amt);
	gs_effect_set_float(filter->param_shadows_amt, filter->shadows_amt);
	gs_effect_set_float(filter->param_highlights_amt, filter->highlights_amt);
	gs_effect_set_float(filter->param_temperature_amt, filter->temperature_amt);
	gs_effect_set_float(filter->param_tint_amt, filter->tint_amt);
	gs_effect_set_float(filter->param_saturation_amt, filter->saturation_amt);
	gs_effect_set_float(filter->param_deyellow_amt, filter->deyellow_amt);
}

static void render_quad_to_texrender(gs_texrender_t *target, uint32_t w, uint32_t h,
				     gs_effect_t *effect, const char *tech_name,
				     gs_texture_t *src_tex)
{
	gs_texrender_reset(target);
	if (!gs_texrender_begin(target, w, h))
		return;

	struct vec4 clear_color;
	vec4_zero(&clear_color);
	gs_clear(GS_CLEAR_COLOR, &clear_color, 0.0f, 0);
	gs_ortho(0.0f, static_cast<float>(w), 0.0f, static_cast<float>(h), -100.0f, 100.0f);

	gs_blend_state_push();
	gs_enable_blending(false);

	while (gs_effect_loop(effect, tech_name)) {
		gs_draw_sprite(src_tex, 0, w, h);
	}

	gs_blend_state_pop();
	gs_texrender_end(target);
}

static void beauty_blur_video_render(void *data, gs_effect_t *effect)
{
	UNUSED_PARAMETER(effect);
	auto *filter = static_cast<beauty_blur_data *>(data);

	obs_source_t *target = obs_filter_get_target(filter->context);
	if (!target || !filter->beauty_effect || !filter->blur_effect) {
		obs_source_skip_video_filter(filter->context);
		return;
	}

	uint32_t width = obs_source_get_base_width(target);
	uint32_t height = obs_source_get_base_height(target);
	if (width == 0 || height == 0) {
		obs_source_skip_video_filter(filter->context);
		return;
	}

	const bool blur_active = (filter->blur_mode != BLUR_MODE_OFF) && (filter->blur_strength > 0.005f);
	const bool grade_active = filter->color_enabled || (filter->style_preset != STYLE_CUSTOM) ||
				  (filter->bloom_strength > 0.005f) || (filter->vignette_strength > 0.005f);
	const bool need_blur_tex = blur_active || (filter->bloom_strength > 0.005f) ||
				   (filter->style_preset != STYLE_CUSTOM);

	if (!filter->beauty_enabled && !blur_active && !grade_active) {
		obs_source_skip_video_filter(filter->context);
		return;
	}

	// Pass 1: Render upstream source (+ beauty restricted to person skin) into beauty_texrender
	if (!obs_source_process_filter_begin(filter->context, GS_RGBA, OBS_NO_DIRECT_RENDERING))
		return;

	set_beauty_params(filter, width, height);

	gs_texrender_reset(filter->beauty_texrender);
	if (!gs_texrender_begin(filter->beauty_texrender, width, height)) {
		obs_source_process_filter_end(filter->context, filter->beauty_effect, width, height);
		return;
	}
	struct vec4 clear_color;
	vec4_zero(&clear_color);
	gs_clear(GS_CLEAR_COLOR, &clear_color, 0.0f, 0);
	gs_ortho(0.0f, static_cast<float>(width), 0.0f, static_cast<float>(height), -100.0f, 100.0f);
	obs_source_process_filter_end(filter->context, filter->beauty_effect, width, height);
	gs_texrender_end(filter->beauty_texrender);

	gs_texture_t *beauty_tex = gs_texrender_get_texture(filter->beauty_texrender);
	if (!beauty_tex)
		return;

	// Pass 2: Non-blocking double-buffered AI portrait segmentation (throttled to ~15-20Hz so RX 560 never stalls)
	filter->frame_counter++;
	if ((filter->blur_mode == BLUR_MODE_AI || filter->beauty_enabled) && filter->segmenter.IsReady()) {
		int ai_w = filter->segmenter.InputWidth();
		int ai_h = filter->segmenter.InputHeight();

		if (!filter->ai_stagesurface[0] || filter->ai_stage_w != ai_w || filter->ai_stage_h != ai_h) {
			for (int i = 0; i < 2; ++i) {
				if (filter->ai_stagesurface[i])
					gs_stagesurface_destroy(filter->ai_stagesurface[i]);
				filter->ai_stagesurface[i] = gs_stagesurface_create(
					static_cast<uint32_t>(ai_w), static_cast<uint32_t>(ai_h), GS_RGBA);
				filter->ai_stage_ready[i] = false;
			}
			filter->ai_stage_w = ai_w;
			filter->ai_stage_h = ai_h;
			filter->ai_stage_idx = 0;
		}

		// Stage & read back every 2nd frame (~30Hz mask tracking) only when AI worker is idle
		if ((filter->frame_counter % 2 == 0) && !filter->segmenter.IsBusy()) {
			int write_idx = filter->ai_stage_idx;
			int read_idx = 1 - write_idx;

			// 1) Read the PREVIOUSLY staged surface (already finished DMA -> zero GPU stall!)
			if (filter->ai_stage_ready[read_idx] && filter->ai_stagesurface[read_idx]) {
				uint8_t *stage_data = nullptr;
				uint32_t stage_linesize = 0;
				if (gs_stagesurface_map(filter->ai_stagesurface[read_idx], &stage_data,
							&stage_linesize)) {
					filter->segmenter.SubmitFrame(stage_data, stage_linesize, ai_w, ai_h);
					gs_stagesurface_unmap(filter->ai_stagesurface[read_idx]);
				}
			}

			// 2) Async-stage the current downscaled frame into write_idx for a future frame
			gs_effect_set_texture(filter->param_blur_image, beauty_tex);
			render_quad_to_texrender(filter->ai_texrender, static_cast<uint32_t>(ai_w),
						 static_cast<uint32_t>(ai_h), filter->blur_effect, "Copy",
						 beauty_tex);
			gs_texture_t *ai_tex = gs_texrender_get_texture(filter->ai_texrender);
			if (ai_tex && filter->ai_stagesurface[write_idx]) {
				gs_stage_texture(filter->ai_stagesurface[write_idx], ai_tex);
				filter->ai_stage_ready[write_idx] = true;
				filter->ai_stage_idx = read_idx;
			}
		}

		int mw = 0, mh = 0;
		if (filter->segmenter.GetLatestMask(filter->mask_upload_buf, mw, mh, filter->mask_version)) {
			if (!filter->mask_texture || filter->mask_tex_w != mw || filter->mask_tex_h != mh) {
				if (filter->mask_texture)
					gs_texture_destroy(filter->mask_texture);
				const uint8_t *init_ptr = filter->mask_upload_buf.data();
				filter->mask_texture = gs_texture_create(
					static_cast<uint32_t>(mw), static_cast<uint32_t>(mh),
					GS_R8, 1, &init_ptr, GS_DYNAMIC);
				filter->mask_tex_w = mw;
				filter->mask_tex_h = mh;
			} else {
				gs_texture_set_image(filter->mask_texture, filter->mask_upload_buf.data(),
						     static_cast<uint32_t>(mw), false);
			}
		}
	}

	// Pass 3: Fast quarter-resolution 2-pass separable Gaussian blur (8x faster & creamier bokeh on RX 560)
	gs_texture_t *blurred_tex = beauty_tex;
	if (need_blur_tex) {
		uint32_t bw = std::max(1u, width / 4);
		uint32_t bh = std::max(1u, height / 4);
		struct vec2 blur_texel = {1.0f / static_cast<float>(bw), 1.0f / static_cast<float>(bh)};
		struct vec2 dir_h = {1.0f, 0.0f};
		struct vec2 dir_v = {0.0f, 1.0f};
		float base_radius = blur_active ? (0.8f + filter->blur_strength * 3.2f) : 1.6f;

		gs_effect_set_texture(filter->param_blur_image, beauty_tex);
		gs_effect_set_vec2(filter->param_blur_texel_size, &blur_texel);
		gs_effect_set_vec2(filter->param_blur_dir, &dir_h);
		gs_effect_set_float(filter->param_blur_radius, base_radius);
		render_quad_to_texrender(filter->blur_texrender_a, bw, bh, filter->blur_effect, "Blur", beauty_tex);

		gs_texture_t *blur_a_tex = gs_texrender_get_texture(filter->blur_texrender_a);
		gs_effect_set_texture(filter->param_blur_image, blur_a_tex);
		gs_effect_set_vec2(filter->param_blur_dir, &dir_v);
		render_quad_to_texrender(filter->blur_texrender_b, bw, bh, filter->blur_effect, "Blur", blur_a_tex);

		gs_texture_t *b = gs_texrender_get_texture(filter->blur_texrender_b);
		if (b)
			blurred_tex = b;
	}

	// Pass 4: Final composite + Black Pro-Mist + Color Grading + Style Preset + Vignette
	set_grading_params(filter);

	const char *tech_name = "Copy";
	if (!blur_active) {
		gs_effect_set_texture(filter->param_blur_image, beauty_tex);
		gs_effect_set_texture(filter->param_blur_blurred_image, blurred_tex);
		tech_name = grade_active ? "GradeOnly" : "Copy";
	} else if (filter->blur_mode == BLUR_MODE_FULL) {
		gs_effect_set_texture(filter->param_blur_blurred_image, blurred_tex);
		tech_name = "CompositeFull";
	} else if (filter->blur_mode == BLUR_MODE_RADIAL) {
		struct vec2 center = {0.5f, 0.48f};
		gs_effect_set_texture(filter->param_blur_image, beauty_tex);
		gs_effect_set_texture(filter->param_blur_blurred_image, blurred_tex);
		gs_effect_set_vec2(filter->param_focus_center, &center);
		gs_effect_set_float(filter->param_focus_radius, filter->focus_radius);
		gs_effect_set_float(filter->param_focus_softness, filter->focus_softness);
		gs_effect_set_float(filter->param_aspect_ratio,
				    static_cast<float>(width) / static_cast<float>(height));
		tech_name = "CompositeRadial";
	} else if (filter->blur_mode == BLUR_MODE_AI && filter->mask_texture) {
		struct vec2 mask_texel = {1.0f / static_cast<float>(filter->mask_tex_w),
					  1.0f / static_cast<float>(filter->mask_tex_h)};
		gs_effect_set_texture(filter->param_blur_image, beauty_tex);
		gs_effect_set_texture(filter->param_blur_blurred_image, blurred_tex);
		gs_effect_set_texture(filter->param_blur_mask_image, filter->mask_texture);
		gs_effect_set_vec2(filter->param_mask_texel_size, &mask_texel);
		gs_effect_set_float(filter->param_mask_threshold, filter->mask_threshold);
		gs_effect_set_float(filter->param_mask_feather, filter->mask_feather);
		tech_name = "CompositeAI";
	} else {
		gs_effect_set_texture(filter->param_blur_image, beauty_tex);
		gs_effect_set_texture(filter->param_blur_blurred_image, blurred_tex);
		tech_name = grade_active ? "GradeOnly" : "Copy";
	}

	gs_blend_state_push();
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
	while (gs_effect_loop(filter->blur_effect, tech_name)) {
		gs_draw_sprite(beauty_tex, 0, width, height);
	}
	gs_blend_state_pop();
}

static struct obs_source_info beauty_blur_filter_info = {};

bool obs_module_load(void)
{
	beauty_blur_filter_info.id = "obs_beauty_blur_filter";
	beauty_blur_filter_info.type = OBS_SOURCE_TYPE_FILTER;
	beauty_blur_filter_info.output_flags = OBS_SOURCE_VIDEO;
	beauty_blur_filter_info.get_name = beauty_blur_get_name;
	beauty_blur_filter_info.create = beauty_blur_create;
	beauty_blur_filter_info.destroy = beauty_blur_destroy;
	beauty_blur_filter_info.get_defaults = beauty_blur_defaults;
	beauty_blur_filter_info.get_properties = beauty_blur_properties;
	beauty_blur_filter_info.update = beauty_blur_update;
	beauty_blur_filter_info.video_render = beauty_blur_video_render;

	obs_register_source(&beauty_blur_filter_info);
	blog(LOG_INFO, "[obs-beauty-blur] Plugin loaded successfully.");
	return true;
}

void obs_module_unload(void)
{
	blog(LOG_INFO, "[obs-beauty-blur] Plugin unloaded.");
}
