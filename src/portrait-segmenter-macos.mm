#import <CoreVideo/CoreVideo.h>
#import <Foundation/Foundation.h>
#import <Vision/Vision.h>

#include "portrait-segmenter.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include <obs-module.h>

struct PortraitSegmenter::OrtState {
	VNSequenceRequestHandler *seq_handler = nil;
	VNGeneratePersonSegmentationRequest *request = nil;
	CVPixelBufferRef reusable_pb = nullptr;
};

PortraitSegmenter::PortraitSegmenter() : ort_(std::make_unique<OrtState>()) {}

PortraitSegmenter::~PortraitSegmenter()
{
	Shutdown();
}

bool PortraitSegmenter::Init(const std::string &model_path)
{
	(void)model_path;
	Shutdown();

	@autoreleasepool {
		if (@available(macOS 12.0, *)) {
			ort_->seq_handler = [[VNSequenceRequestHandler alloc] init];
			ort_->request = [[VNGeneratePersonSegmentationRequest alloc] init];
			ort_->request.qualityLevel = VNGeneratePersonSegmentationRequestQualityLevelFast;
			ort_->request.outputPixelFormat = kCVPixelFormatType_OneComponent8;

			// 192x144: ultra-fast (~2-3ms) for tight sync and minimal RX 560 GPU load
			input_w_ = 192;
			input_h_ = 144;
			output_w_ = 0;
			output_h_ = 0;

			NSDictionary *attrs = @{
				(id)kCVPixelBufferCGImageCompatibilityKey : @YES,
				(id)kCVPixelBufferCGBitmapContextCompatibilityKey : @YES,
			};
			CVPixelBufferCreate(kCFAllocatorDefault, input_w_, input_h_,
					    kCVPixelFormatType_32BGRA,
					    (__bridge CFDictionaryRef)attrs, &ort_->reusable_pb);

			stop_.store(false);
			ready_.store(true);
			worker_ = std::thread(&PortraitSegmenter::WorkerLoop, this);
			blog(LOG_INFO,
			     "[obs-beauty-blur] Apple Vision Fast Segmentation initialized (192x144, low-latency).");
			return true;
		} else {
			blog(LOG_WARNING,
			     "[obs-beauty-blur] macOS 12.0+ required for Apple Vision AI background blur.");
			return false;
		}
	}
}

void PortraitSegmenter::Shutdown()
{
	stop_.store(true);
	ready_.store(false);
	input_cv_.notify_all();
	if (worker_.joinable()) {
		worker_.join();
	}

	@autoreleasepool {
		if (ort_) {
			if (ort_->reusable_pb) {
				CVPixelBufferRelease(ort_->reusable_pb);
				ort_->reusable_pb = nullptr;
			}
			ort_->request = nil;
			ort_->seq_handler = nil;
		}
	}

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
		return;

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
	if (mask_version_ == 0 || mask_version_ == in_out_version || output_w_ <= 0 || output_h_ <= 0)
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
	@autoreleasepool {
		if (!ort_->seq_handler || !ort_->request || !ort_->reusable_pb)
			return;

		CVPixelBufferRef pixel_buf = ort_->reusable_pb;
		CVPixelBufferLockBaseAddress(pixel_buf, 0);
		uint8_t *dst_base = static_cast<uint8_t *>(CVPixelBufferGetBaseAddress(pixel_buf));
		size_t dst_stride = CVPixelBufferGetBytesPerRow(pixel_buf);

		// Convert RGBA -> BGRA into persistent CVPixelBuffer (zero allocation)
		for (int y = 0; y < input_h_; ++y) {
			const uint8_t *src_row = rgba.data() + static_cast<size_t>(y) * input_w_ * 4;
			uint8_t *dst_row = dst_base + static_cast<size_t>(y) * dst_stride;
			for (int x = 0; x < input_w_; ++x) {
				dst_row[x * 4 + 0] = src_row[x * 4 + 2]; // B
				dst_row[x * 4 + 1] = src_row[x * 4 + 1]; // G
				dst_row[x * 4 + 2] = src_row[x * 4 + 0]; // R
				dst_row[x * 4 + 3] = src_row[x * 4 + 3]; // A
			}
		}
		CVPixelBufferUnlockBaseAddress(pixel_buf, 0);

		NSError *err = nil;
		BOOL ok = [ort_->seq_handler performRequests:@[ ort_->request ]
					     onCVPixelBuffer:pixel_buf
						 orientation:kCGImagePropertyOrientationUp
						       error:&err];
		if (!ok || err != nil)
			return;

		VNPixelBufferObservation *obs = ort_->request.results.firstObject;
		if (!obs || !obs.pixelBuffer)
			return;

		CVPixelBufferRef mask_pb = obs.pixelBuffer;
		CVPixelBufferLockBaseAddress(mask_pb, kCVPixelBufferLock_ReadOnly);

		int mw = static_cast<int>(CVPixelBufferGetWidth(mask_pb));
		int mh = static_cast<int>(CVPixelBufferGetHeight(mask_pb));
		size_t m_stride = CVPixelBufferGetBytesPerRow(mask_pb);
		const uint8_t *m_base =
			static_cast<const uint8_t *>(CVPixelBufferGetBaseAddress(mask_pb));

		const size_t total = static_cast<size_t>(mw) * static_cast<size_t>(mh);
		const float base_keep = std::clamp(temporal_alpha_.load(), 0.0f, 0.85f);

		{
			std::lock_guard<std::mutex> lock(output_mutex_);
			output_w_ = mw;
			output_h_ = mh;

			if (prev_mask_f_.size() != total) {
				prev_mask_f_.resize(total);
				for (int y = 0; y < mh; ++y) {
					const uint8_t *row = m_base + static_cast<size_t>(y) * m_stride;
					for (int x = 0; x < mw; ++x) {
						prev_mask_f_[static_cast<size_t>(y) * mw + x] =
							static_cast<float>(row[x]);
					}
				}
			} else {
				// Motion-adaptive temporal smoothing:
				// Steady edges when still, instant low-latency sync when moving head/hands!
				for (int y = 0; y < mh; ++y) {
					const uint8_t *row = m_base + static_cast<size_t>(y) * m_stride;
					for (int x = 0; x < mw; ++x) {
						size_t idx = static_cast<size_t>(y) * mw + x;
						float cur = static_cast<float>(row[x]);
						float prev = prev_mask_f_[idx];
						float diff = std::fabs(cur - prev);
						float motion = std::min(1.0f, diff * (1.0f / 42.0f));
						float keep = base_keep * (1.0f - motion * 0.92f);
						prev_mask_f_[idx] = prev * keep + cur * (1.0f - keep);
					}
				}
			}

			latest_mask_.resize(total);
			for (size_t i = 0; i < total; ++i) {
				int v = static_cast<int>(prev_mask_f_[i] + 0.5f);
				latest_mask_[i] = static_cast<uint8_t>(std::clamp(v, 0, 255));
			}
			mask_version_++;
		}

		CVPixelBufferUnlockBaseAddress(mask_pb, kCVPixelBufferLock_ReadOnly);
	}
}
