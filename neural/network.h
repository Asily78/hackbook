// SPDX-License-Identifier: GPL-3.0-or-later
// A network as an app gives it to Android, and what becomes of it on the Neural Engine
#pragma once
#include <memory>
#include <string>
#include <vector>
#include "program.h"

namespace engine {

// The numbers are those of Android's interface
enum Kind : int { FLOAT = 0, INT = 1, TENSOR_FLOAT = 3, TENSOR_INT = 4, QUANT8 = 5, BOOL = 6, TENSOR_HALF = 8, HALF = 10, QUANT8_CHANNEL = 11, QUANT8_SIGNED = 14 };
enum Life : int { BETWEEN = 0, INPUT = 1, OUTPUT = 2, KEPT_COPY = 3, KEPT_POOL = 4, NONE = 5 };

struct Operand {
	int kind = 0, zero = 0, life = 0, channel = -1;
	float scale = 0;
	std::vector<int> dims;
	std::vector<float> scales;	// For each channel
	const uint8_t *data = nullptr;	// Only what is kept in the model
	size_t size = 0;
};
struct Layer { int type = 0; std::vector<int> in, out; };
struct Model {
	std::vector<Operand> operands;
	std::vector<Layer> layers;
	std::vector<int> inputs, outputs;
	bool relaxed = false;	// The app is content with 16 bits where it wrote 32
};

// The work in the order in which it is done. The engine gets it as a program, and check() does it once on the processor
struct Step {
	enum What { CONV, ACT, SCALAR, TWO, POOL, MEAN } what;
	int in = -1, in2 = -1, out = -1;
	uint32_t to = 0, from = 0;
	Conv conv{};
	After after{};
	float scale = 1, add = 0;
	Two two{};
	Pool pool{};
};
struct Plan {
	struct Value { Dims dims; int use; int operand; };	// use as in Builder: 1 comes in, 2 goes out
	std::vector<Value> values;
	std::vector<Step> steps;
	uint64_t work = 0;	// Multiplications
	std::string why;
	bool compile(Program &p);
	uint64_t load(const Step &s) const;
};

size_t width(int kind);
uint64_t count(const Operand &o);
// Which layers the engine takes. A network with less work than "least" is faster and cheaper on the processor
std::vector<bool> supported(const Model &m, uint64_t least = 0);
bool plan(const Model &m, Plan &p);

// The networks of trial.cpp. room keeps their numbers
void trial(int turn, Model &m, std::vector<std::vector<uint8_t>> &room);

// Numbers of the app to and from rows of the engine
void fill(const Operand &o, const uint8_t *from, const Dims &d, uint16_t *to);
void empty(const Operand &o, const uint16_t *from, const Dims &d, uint8_t *to);

// Does the plan on the processor. One field for each value, channel after channel, without gaps
void reference(const Plan &p, std::vector<std::vector<float>> &values);

// The engine itself, or for tests the processor in its place
class Engine {
public:
	virtual ~Engine() = default;
	virtual uint16_t *surface(int i) = 0;	// In the order of Program::surfaces
	virtual bool run() = 0;
	static std::unique_ptr<Engine> load(const Program &p, const Plan &plan);
};

// Lets both do the same with numbers that nobody chose, and compares
bool check(const Model &m, const Plan &p, const Program &g, Engine &e, std::string &why);
}
