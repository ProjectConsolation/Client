#pragma once
#include <memory>

namespace legends_postfx
{
	enum class frame_phase { idle, capturing, ready, recovery };
	enum class frame_begin_result { ready, busy, unavailable, capture_failed, recovery_required };

	// Backend-independent lifetime/commit policy. Capture must be read-only with
	// respect to native/device bindings; prepare may partially mutate them.
	// GPU restoration succeeds BEFORE CPU restoration and snapshot destruction.
	// Backend and this controller must outlive rendering and be serialized with
	// native release/reset. Never destroy an active controller without release().
	template <typename Backend>
	class frame_transaction
	{
		Backend& backend_;
		std::unique_ptr<typename Backend::snapshot> active_;
		frame_phase phase_ = frame_phase::idle;
		bool drawing_{};
	public:
		explicit frame_transaction(Backend& backend) : backend_(backend) {}
		frame_transaction(const frame_transaction&) = delete;
		frame_transaction& operator=(const frame_transaction&) = delete;
		frame_phase phase() const noexcept { return phase_; }
		auto* active() noexcept { return active_.get(); }
		void require_recovery() noexcept { if (active_) phase_ = frame_phase::recovery; }
		bool drawing() const noexcept { return drawing_; }
		bool begin_draw()
		{
			if (phase_ != frame_phase::ready || drawing_ || !backend_.ready()) return false;
			drawing_ = true;
			return true;
		}
		void end_draw() noexcept { drawing_ = false; }

		frame_begin_result begin()
		{
			if (phase_ != frame_phase::idle) return frame_begin_result::busy;
			if (!backend_.ready()) return frame_begin_result::unavailable;
			phase_ = frame_phase::capturing;
			try
			{
				active_ = backend_.capture();
				if (!active_) { phase_ = frame_phase::idle; return frame_begin_result::capture_failed; }
				// Publish ownership BEFORE the first potentially mutating operation.
				phase_ = frame_phase::recovery;
				if (!backend_.ready() || !backend_.prepare(*active_)) return frame_begin_result::recovery_required;
				phase_ = frame_phase::ready;
				return frame_begin_result::ready;
			}
			catch (...)
			{
				phase_ = active_ ? frame_phase::recovery : frame_phase::idle;
				return active_ ? frame_begin_result::recovery_required : frame_begin_result::capture_failed;
			}
		}

		bool finish()
		{
			if (drawing_) return false;
			if (phase_ == frame_phase::idle) return true;
			if (phase_ == frame_phase::capturing) return false;
			phase_ = frame_phase::recovery;
			try { if (!backend_.restore_gpu(*active_)) return false; }
			catch (...) { return false; }
			backend_.restore_cpu(*active_); // Must not throw or make device calls.
			active_.reset();
			phase_ = frame_phase::idle;
			return true;
		}

		bool release() noexcept
		{
			backend_.invalidate(); // Gate reentry before restoring/freeing anything.
			if (phase_ == frame_phase::capturing || drawing_) return false;
			if (active_)
			{
				// Reset/shutdown path: never attempt GPU state restoration here.
				backend_.restore_cpu(*active_);
				active_.reset();
			}
			phase_ = frame_phase::idle;
			backend_.invalidate_tracking();
			return backend_.clear_resources();
		}
	};
}
