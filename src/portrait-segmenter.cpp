#include "portrait-segmenter.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include <obs-module.h>

#ifdef ENABLE_ONNXRUNTIME
#include <onnxruntime_cxx_api.h>
#ifdef USE_DML
#include <dml_provider_factory.h>
#endif
#endif

struct PortraitSegmenter::OrtState {
#ifdef ENABLE_ONNXRUNTIME
	Ort::Env env{ORT_LOGGING_LEVEL_WARNING, "obs-beauty-blur"};
	std::unique_ptr<Ort::Session> session;
	Ort::MemoryInfo mem_info{Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault)};
	std::string input_name;
	std::string output_name;
	std::vector<int64_t> input_shape;
#endif
};

PortraitSegmenter::PortraitSegmenter() : ort_(std::make_unique<OrtState>()) {}

PortraitSegmenter::~PortraitSegmenter()
{
	Shutdown();
}

bool PortraitSegmenter::Init(const std::string &model_path)
{
	Shutdown();

#ifndef ENABLE_ONNXRUNTIME
	(void)model_path;
	blog(LOG_WARNING, "[obs-beauty-blur] Built without ONNX Runtime; AI background blur disabled.");
	return false;
#else
	if (model_path.empty()) {
		blog(LOG_WARNING, "[obs-beauty-blur] Model path is empty.");
		return false;
	}

	try {
		Ort::SessionOptions opts;
		opts.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
		opts.SetIntraOpNumThreads(2);
		opts.SetInterOpNumThreads(1);

#if defined(_WIN32) && defined(USE_DML)
		// Enable DirectML on Windows (supports AMD RX 560 via DirectX 12)
		opts.DisableMemPattern();
		opts.SetExecutionMode(ExecutionMode::ORT_SEQUENTIAL);
		OrtStatus *dml_status = OrtSessionOptionsAppendExecutionProvider_DML(opts, 0);
		if (dml_status != nullptr) {
			blog(LOG_WARNING, "[obs-beauty-blur] DirectML EP unavailable, falling back to CPU.");
			Ort::GetApi().ReleaseStatus(dml_status);
		} else {
			blog(LOG_INFO, "[obs-beauty-blur] DirectML GPU execution provider enabled.");
		}
#endif

#ifdef _WIN32
		std::wstring wpath(model_path.begin(), model_path.end());
		ort_->session = std::make_unique<Ort::Session>(ort_->env, wpath.c_str(), opts);
#else
		ort_->session = std::make_unique<Ort::Session>(ort_->env, model_path.c_str(), opts);
#endif

		Ort::AllocatorWithDefaultOptions allocator;
		auto in_name = ort_->session->GetInputNameAllocated(0, allocator);
		auto out_name = ort_->session->GetOutputNameAllocated(0, allocator);
		ort_->input_name = in_name.get();
		ort_->output_name = out_name.get();

		auto in_info = ort_->session->GetInputTypeInfo(0).GetTensorTypeAndShapeInfo();
		auto in_dims = in_info.GetShape();
		if (in_dims.size() == 4) {
			if (in_dims[3] == 3) {
				// NHWC: [1, H, W, 3]
				input_nhwc_ = true;
				input_h_ = in_dims[1] > 0 ? static_cast<int>(in_dims[1]) : 256;
				input_w_ = in_dims[2] > 0 ? static_cast<int>(in_dims[2]) : 256;
				ort_->input_shape = {1, input_h_, input_w_, 3};
			} else {
				// NCHW: [1, 3, H, W]
				input_nhwc_ = false;
				input_h_ = in_dims[2] > 0 ? static_cast<int>(in_dims[2]) : 256;
				input_w_ = in_dims[3] > 0 ? static_cast<int>(in_dims[3]) : 256;
				ort_->input_shape = {1, 3, input_h_, input_w_};
			}
		}

		auto out_info = ort_->session->GetOutputTypeInfo(0).GetTensorTypeAndShapeInfo();
		auto out_dims = out_info.GetShape();
		if (out_dims.size() == 4) {
			if (out_dims[3] <= 4 && out_dims[1] > 4) {
				// NHWC: [1, H, W, C]
				output_nhwc_ = true;
				output_h_ = out_dims[1] > 0 ? static_cast<int>(out_dims[1]) : input_h_;
				output_w_ = out_dims[2] > 0 ? static_cast<int>(out_dims[2]) : input_w_;
				output_channels_ = out_dims[3] > 0 ? static_cast<int>(out_dims[3]) : 1;
			} else {
				// NCHW: [1, C, H, W]
				output_nhwc_ = false;
				output_channels_ = out_dims[1] > 0 ? static_cast<int>(out_dims[1]) : 1;
				output_h_ = out_dims[2] > 0 ? static_cast<int>(out_dims[2]) : input_h_;
				output_w_ = out_dims[3] > 0 ? static_cast<int>(out_dims[3]) : input_w_;
			}
		} else if (out_dims.size() == 3) {
			output_nhwc_ = true;
			output_h_ = out_dims[1] > 0 ? static_cast<int>(out_dims[1]) : input_h_;
			output_w_ = out_dims[2] > 0 ? static_cast<int>(out_dims[2]) : input_w_;
			output_channels_ = 1;
		}

		blog(LOG_INFO,
		     "[obs-beauty-blur] Loaded ONNX model: %s (in=%dx%d %s, out=%dx%dx%d %s)",
		     model_path.c_str(), input_w_, input_h_, input_nhwc_ ? "NHWC" : "NCHW",
		     output_w_, output_h_, output_channels_, output_nhwc_ ? "NHWC" : "NCHW");

		stop_.store(false);
		ready_.store(true);
		worker_ = std::thread(&PortraitSegmenter::WorkerLoop, this);
		return true;
	} catch (const std::exception &e) {
		blog(LOG_ERROR, "[obs-beauty-blur] Failed to init ONNX Runtime: %s", e.what());
		ort_->session.reset();
		ready_.store(false);
		return false;
	}
#endif
}

void PortraitSegmenter::Shutdown()
{
	stop_.store(true);
	ready_.store(false);
	input_cv_.notify_all();
	if (worker_.joinable()) {
		worker_.join();
	}
#ifdef ENABLE_ONNXRUNTIME
	if (ort_) {
		ort_->session.reset();
	}
#endif
	std::lock_guard<std::mutex> lock(output_mutex_);
	prev_mask_f_.clear();
	latest_mask_.clear();
	mask_version_ = 0;
}

void PortraitSegmenter::SubmitFrame(const uint8_t *rgba, uint32_t linesize, int width, int height)
{
	if (!ready_.load() || !rgba || width != input_w_ || height != input_h_)
		return;

	std::unique_lock<std::mutex> lock(input_mutex_, std::try_to_lock);
	if (!lock.owns_lock() || worker_busy_)
		return; // Drop frame if busy to keep OBS 60fps smooth

	const size_t row_bytes = static_cast<size_t>(width) * 4;
	pending_rgba_.resize(row_bytes * static_cast<size_t>(height));
	for (int y = 0; y < height; ++y) {
		std::memcpy(pending_rgba_.data() + static_cast<size_t>(y) * row_bytes,
			    rgba + static_cast<size_t>(y) * linesize, row_bytes);
	}
	has_pending_ = true;
	lock.unlock();
	input_cv_.notify_one();
}

bool PortraitSegmenter::GetLatestMask(std::vector<uint8_t> &out_mask, int &out_w, int &out_h,
				      uint64_t &in_out_version)
{
	std::lock_guard<std::mutex> lock(output_mutex_);
	if (mask_version_ == 0 || mask_version_ == in_out_version)
		return false;

	out_mask = latest_mask_;
	out_w = output_w_;
	out_h = output_h_;
	in_out_version = mask_version_;
	return true;
}

void PortraitSegmenter::WorkerLoop()
{
	std::vector<uint8_t> local_rgba;
	while (!stop_.load()) {
		{
			std::unique_lock<std::mutex> lock(input_mutex_);
			input_cv_.wait(lock, [this] { return stop_.load() || has_pending_; });
			if (stop_.load())
				break;
			local_rgba.swap(pending_rgba_);
			has_pending_ = false;
			worker_busy_ = true;
			busy_.store(true);
		}

		RunInference(local_rgba);

		{
			std::lock_guard<std::mutex> lock(input_mutex_);
			worker_busy_ = false;
			busy_.store(false);
		}
	}
}

void PortraitSegmenter::RunInference(const std::vector<uint8_t> &rgba)
{
#ifndef ENABLE_ONNXRUNTIME
	(void)rgba;
#else
	if (!ort_->session)
		return;

	try {
		const size_t num_pixels = static_cast<size_t>(input_w_) * static_cast<size_t>(input_h_);
		std::vector<float> input_tensor_data(num_pixels * 3);

		if (input_nhwc_) {
			for (size_t i = 0; i < num_pixels; ++i) {
				input_tensor_data[i * 3 + 0] = rgba[i * 4 + 0] * (1.0f / 255.0f);
				input_tensor_data[i * 3 + 1] = rgba[i * 4 + 1] * (1.0f / 255.0f);
				input_tensor_data[i * 3 + 2] = rgba[i * 4 + 2] * (1.0f / 255.0f);
			}
		} else {
			for (size_t i = 0; i < num_pixels; ++i) {
				input_tensor_data[0 * num_pixels + i] = rgba[i * 4 + 0] * (1.0f / 255.0f);
				input_tensor_data[1 * num_pixels + i] = rgba[i * 4 + 1] * (1.0f / 255.0f);
				input_tensor_data[2 * num_pixels + i] = rgba[i * 4 + 2] * (1.0f / 255.0f);
			}
		}

		Ort::Value input_tensor = Ort::Value::CreateTensor<float>(
			ort_->mem_info, input_tensor_data.data(), input_tensor_data.size(),
			ort_->input_shape.data(), ort_->input_shape.size());

		const char *input_names[] = {ort_->input_name.c_str()};
		const char *output_names[] = {ort_->output_name.c_str()};

		auto outputs = ort_->session->Run(Ort::RunOptions{nullptr}, input_names,
						  &input_tensor, 1, output_names, 1);
		if (outputs.empty())
			return;

		const float *out_data = outputs[0].GetTensorData<float>();
		const size_t out_pixels = static_cast<size_t>(output_w_) * static_cast<size_t>(output_h_);

		std::vector<float> cur_mask(out_pixels);
		if (output_channels_ == 1) {
			for (size_t i = 0; i < out_pixels; ++i) {
				float v = out_data[i];
				// Clamp probabilities to [0, 1]
				cur_mask[i] = std::clamp(v, 0.0f, 1.0f);
			}
		} else if (output_channels_ >= 2) {
			for (size_t i = 0; i < out_pixels; ++i) {
				float bg = output_nhwc_ ? out_data[i * output_channels_ + 0]
							: out_data[0 * out_pixels + i];
				float fg = output_nhwc_ ? out_data[i * output_channels_ + 1]
							: out_data[1 * out_pixels + i];
				// Softmax between bg and fg
				float m = std::max(bg, fg);
				float e_bg = std::exp(bg - m);
				float e_fg = std::exp(fg - m);
				cur_mask[i] = e_fg / (e_bg + e_fg);
			}
		}

		const float base_keep = std::clamp(temporal_alpha_.load(), 0.0f, 0.85f);

		std::lock_guard<std::mutex> lock(output_mutex_);
		if (prev_mask_f_.size() != out_pixels) {
			prev_mask_f_ = cur_mask;
		} else {
			// Motion-adaptive temporal smoothing: steady when still, instant sync when moving
			for (size_t i = 0; i < out_pixels; ++i) {
				float diff = std::fabs(cur_mask[i] - prev_mask_f_[i]);
				float motion = std::min(1.0f, diff * (1.0f / 0.16f));
				float keep = base_keep * (1.0f - motion * 0.92f);
				prev_mask_f_[i] = prev_mask_f_[i] * keep + cur_mask[i] * (1.0f - keep);
			}
		}

		latest_mask_.resize(out_pixels);
		for (size_t i = 0; i < out_pixels; ++i) {
			int v = static_cast<int>(prev_mask_f_[i] * 255.0f + 0.5f);
			latest_mask_[i] = static_cast<uint8_t>(std::clamp(v, 0, 255));
		}
		mask_version_++;
	} catch (const std::exception &e) {
		blog(LOG_WARNING, "[obs-beauty-blur] Inference error: %s", e.what());
	}
#endif
}
