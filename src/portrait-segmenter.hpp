#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class PortraitSegmenter {
public:
	PortraitSegmenter();
	~PortraitSegmenter();

	// Initialize ONNX Runtime session and start worker thread.
	// Returns true on success.
	bool Init(const std::string &model_path);

	// Stop worker thread and release ONNX Runtime resources.
	void Shutdown();

	bool IsReady() const { return ready_.load(); }
	bool IsBusy() const { return busy_.load(); }
	int InputWidth() const { return input_w_; }
	int InputHeight() const { return input_h_; }

	void SetTemporalSmoothing(float alpha) { temporal_alpha_.store(alpha); }

	// Non-blocking frame submission (RGBA8, width x height matching InputWidth x InputHeight).
	// Drops the frame if worker is currently busy so OBS render thread never blocks.
	void SubmitFrame(const uint8_t *rgba, uint32_t linesize, int width, int height);

	// Copy latest R8 mask if version > last_version. Returns true if updated.
	bool GetLatestMask(std::vector<uint8_t> &out_mask, int &out_w, int &out_h,
			   uint64_t &in_out_version);

private:
	void WorkerLoop();
	void RunInference(const std::vector<uint8_t> &rgba);

	struct OrtState;
	std::unique_ptr<OrtState> ort_;

	std::atomic<bool> ready_{false};
	std::atomic<bool> stop_{false};
	std::atomic<bool> busy_{false};
	std::atomic<float> temporal_alpha_{0.5f};

	int input_w_ = 256;
	int input_h_ = 256;
	int output_w_ = 256;
	int output_h_ = 256;
	bool input_nhwc_ = true;
	bool output_nhwc_ = true;
	int output_channels_ = 1;

	std::thread worker_;
	std::mutex input_mutex_;
	std::condition_variable input_cv_;
	std::vector<uint8_t> pending_rgba_;
	bool has_pending_ = false;
	bool worker_busy_ = false;

	std::mutex output_mutex_;
	std::vector<float> prev_mask_f_;
	std::vector<uint8_t> latest_mask_;
	uint64_t mask_version_ = 0;
};
