#pragma once
#include <array>
#include <chrono>
#include <cstdint>
#include <algorithm>

// Only the map thread opts in. Other programs linking common.lib remain inactive.
namespace fa_perf {
using Clock = std::chrono::steady_clock;
using Time = Clock::time_point;
inline double ms(Time start, Time end) {
	return std::chrono::duration<double, std::milli>(end - start).count();
}
enum Part { AI, Walk, Attack, Script, Status, Autosave, Sql, Info, PartCount };
struct Cost {
	uint64_t calls = 0;
	double total = 0, peak = 0;
	void add(double value) {
		++calls;
		total += value;
		if (value > peak) peak = value;
	}
};
struct Window {
	Time start = Clock::now();
	double cpu = 0, wait = 0;
	Cost work, timers, network, late, part[PartCount];
	uint64_t sent = 0, received = 0, packets = 0, blocked = 0, partial = 0, over20 = 0, over50 = 0;
	size_t pending = 0;
	// Linear 0.1 ms buckets through 100 ms. Larger values use 1 ms buckets through 1 second.
	std::array<uint32_t,1901> buckets{};
	void sample(double timer, double net) {
		timers.add(timer);
		network.add(net);
		double value = timer + net;
		work.add(value);
		over20 += value > 20;
		over50 += value > 50;
		auto idx = value < 100 ? size_t(value*10) : value < 1000 ? 900 + size_t(value) : 1900;
		++buckets[idx];
	}
	double p95() const {
		uint64_t target = (work.calls*95+99)/100;
		if (!target) return 0;
		for (size_t i=0;i<buckets.size();++i) {
			if (buckets[i] >= target)
				return i < 1000 ? (i+1)/10.0 : i < 1900 ? double(i-899) : work.peak;
			target -= buckets[i];
		}
		return work.peak;
	}
};
inline thread_local Window* active = nullptr;
inline thread_local uint64_t generation = 0;
inline thread_local void (*publish)(Time) = nullptr;
inline void activate(Window* window) { ++generation; active = window; }
struct Scope {
	Part part;
	uint64_t epoch;
	Time begin;
	explicit Scope(Part which):part(which),epoch(generation),begin(active ? Clock::now() : Time{}){}
	~Scope(){
		if (active && epoch == generation) active->part[part].add(ms(begin, Clock::now()));
	}
};
struct Loop {
	uint64_t epoch = generation;
	Time start{}, split{};
	Loop(){ if (active) { active->wait = 0; start = Clock::now(); } }
	void after_timers(){ if (active) split = Clock::now(); }
	void finish(){
		if (!active || generation != epoch) return;
		const auto end = Clock::now();
		active->sample(ms(start,split), std::max(0.0,ms(split,end)-active->wait));
		if (publish && end-active->start >= std::chrono::seconds(10)) publish(end);
	}
};
}

