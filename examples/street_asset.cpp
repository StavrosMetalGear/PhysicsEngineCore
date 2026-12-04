#include "examples/street_asset.h"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <limits>
#include <set>
#include <utility>

namespace street_asset {

namespace {

constexpr std::uint32_t glbMagic = 0x46546C67u; // "glTF"
constexpr std::uint32_t chunkJson = 0x4E4F534Au; // "JSON"

std::uint32_t readU32(const unsigned char* p)
{
	return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
		(static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

// ---------------------------------------------------------------------------------------------
// Minimal JSON (RFC 8259) parser with a document size limit and a nesting depth limit.

struct JsonValue {
	enum class Type { Null, Bool, Number, String, Array, Object };
	Type type = Type::Null;
	bool boolean = false;
	double number = 0.0;
	std::string string;
	std::vector<JsonValue> items; // Array elements, or Object values
	std::vector<std::string> keys; // Object keys, parallel to items

	const JsonValue* find(const std::string& key) const
	{
		if (type != Type::Object) return nullptr;
		for (std::size_t i = 0; i < keys.size(); ++i) if (keys[i] == key) return &items[i];
		return nullptr;
	}
};

class JsonParser {
public:
	JsonParser(const char* begin, const char* end) : p_(begin), end_(end), begin_(begin) {}

	bool parseDocument(JsonValue& value, std::string& error)
	{
		skipSpace();
		if (!parseValue(value, 0)) { error = "malformed JSON: " + error_ + " at offset " + offset(); return false; }
		skipSpace();
		if (p_ != end_) { error = "malformed JSON: trailing content at offset " + offset(); return false; }
		return true;
	}

private:
	std::string offset() const { return std::to_string(static_cast<std::size_t>(p_ - begin_)); }

	void skipSpace()
	{
		while (p_ != end_ && (*p_ == ' ' || *p_ == '\t' || *p_ == '\n' || *p_ == '\r')) ++p_;
	}

	bool fail(const char* message) { error_ = message; return false; }

	bool literal(const char* text)
	{
		for (const char* t = text; *t; ++t, ++p_) if (p_ == end_ || *p_ != *t) return false;
		return true;
	}

	bool parseValue(JsonValue& value, std::size_t depth)
	{
		if (p_ == end_) return fail("unexpected end of document");
		switch (*p_) {
		case '{': return parseObject(value, depth + 1);
		case '[': return parseArray(value, depth + 1);
		case '"': value.type = JsonValue::Type::String; return parseString(value.string);
		case 't': value.type = JsonValue::Type::Bool; value.boolean = true; return literal("true") || fail("invalid literal");
		case 'f': value.type = JsonValue::Type::Bool; value.boolean = false; return literal("false") || fail("invalid literal");
		case 'n': value.type = JsonValue::Type::Null; return literal("null") || fail("invalid literal");
		default: return parseNumber(value);
		}
	}

	bool parseObject(JsonValue& value, std::size_t depth)
	{
		if (depth > maxJsonDepth) return fail("nesting depth limit exceeded");
		value.type = JsonValue::Type::Object;
		++p_;
		skipSpace();
		if (p_ != end_ && *p_ == '}') { ++p_; return true; }
		for (;;) {
			skipSpace();
			if (p_ == end_ || *p_ != '"') return fail("expected object key");
			std::string key;
			if (!parseString(key)) return false;
			skipSpace();
			if (p_ == end_ || *p_ != ':') return fail("expected ':'");
			++p_;
			skipSpace();
			JsonValue item;
			if (!parseValue(item, depth)) return false;
			value.keys.push_back(std::move(key));
			value.items.push_back(std::move(item));
			skipSpace();
			if (p_ == end_) return fail("unterminated object");
			if (*p_ == ',') { ++p_; continue; }
			if (*p_ == '}') { ++p_; return true; }
			return fail("expected ',' or '}'");
		}
	}

	bool parseArray(JsonValue& value, std::size_t depth)
	{
		if (depth > maxJsonDepth) return fail("nesting depth limit exceeded");
		value.type = JsonValue::Type::Array;
		++p_;
		skipSpace();
		if (p_ != end_ && *p_ == ']') { ++p_; return true; }
		for (;;) {
			skipSpace();
			JsonValue item;
			if (!parseValue(item, depth)) return false;
			value.items.push_back(std::move(item));
			skipSpace();
			if (p_ == end_) return fail("unterminated array");
			if (*p_ == ',') { ++p_; continue; }
			if (*p_ == ']') { ++p_; return true; }
			return fail("expected ',' or ']'");
		}
	}

	bool hex4(std::uint32_t& code)
	{
		code = 0;
		for (int i = 0; i < 4; ++i, ++p_) {
			if (p_ == end_) return false;
			const char c = *p_;
			code <<= 4;
			if (c >= '0' && c <= '9') code |= static_cast<std::uint32_t>(c - '0');
			else if (c >= 'a' && c <= 'f') code |= static_cast<std::uint32_t>(c - 'a' + 10);
			else if (c >= 'A' && c <= 'F') code |= static_cast<std::uint32_t>(c - 'A' + 10);
			else return false;
		}
		return true;
	}

	static void appendUtf8(std::string& out, std::uint32_t code)
	{
		if (code < 0x80) {
			out += static_cast<char>(code);
		} else if (code < 0x800) {
			out += static_cast<char>(0xC0 | (code >> 6));
			out += static_cast<char>(0x80 | (code & 0x3F));
		} else if (code < 0x10000) {
			out += static_cast<char>(0xE0 | (code >> 12));
			out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
			out += static_cast<char>(0x80 | (code & 0x3F));
		} else {
			out += static_cast<char>(0xF0 | (code >> 18));
			out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
			out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
			out += static_cast<char>(0x80 | (code & 0x3F));
		}
	}

	bool parseString(std::string& out)
	{
		++p_; // opening quote
		out.clear();
		while (p_ != end_) {
			const unsigned char c = static_cast<unsigned char>(*p_);
			if (c == '"') { ++p_; return true; }
			if (c < 0x20) return fail("control character in string");
			if (c != '\\') { out += static_cast<char>(c); ++p_; continue; }
			++p_;
			if (p_ == end_) break;
			const char e = *p_++;
			switch (e) {
			case '"': out += '"'; break;
			case '\\': out += '\\'; break;
			case '/': out += '/'; break;
			case 'b': out += '\b'; break;
			case 'f': out += '\f'; break;
			case 'n': out += '\n'; break;
			case 'r': out += '\r'; break;
			case 't': out += '\t'; break;
			case 'u': {
				std::uint32_t code = 0;
				if (!hex4(code)) return fail("invalid \\u escape");
				if (code >= 0xD800 && code <= 0xDBFF) {
					std::uint32_t low = 0;
					if (end_ - p_ < 2 || p_[0] != '\\' || p_[1] != 'u') return fail("unpaired surrogate");
					p_ += 2;
					if (!hex4(low) || low < 0xDC00 || low > 0xDFFF) return fail("unpaired surrogate");
					code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
				} else if (code >= 0xDC00 && code <= 0xDFFF) {
					return fail("unpaired surrogate");
				}
				appendUtf8(out, code);
				break;
			}
			default: return fail("invalid escape");
			}
		}
		return fail("unterminated string");
	}

	bool parseNumber(JsonValue& value)
	{
		const char* start = p_;
		if (p_ != end_ && *p_ == '-') ++p_;
		if (p_ == end_ || *p_ < '0' || *p_ > '9') return fail("invalid value");
		if (*p_ == '0') ++p_;
		else while (p_ != end_ && *p_ >= '0' && *p_ <= '9') ++p_;
		if (p_ != end_ && *p_ == '.') {
			++p_;
			if (p_ == end_ || *p_ < '0' || *p_ > '9') return fail("invalid number");
			while (p_ != end_ && *p_ >= '0' && *p_ <= '9') ++p_;
		}
		if (p_ != end_ && (*p_ == 'e' || *p_ == 'E')) {
			++p_;
			if (p_ != end_ && (*p_ == '+' || *p_ == '-')) ++p_;
			if (p_ == end_ || *p_ < '0' || *p_ > '9') return fail("invalid number");
			while (p_ != end_ && *p_ >= '0' && *p_ <= '9') ++p_;
		}
		double result = 0.0;
		const auto parsed = std::from_chars(start, p_, result);
		if (parsed.ptr != p_) return fail("invalid number");
		if (parsed.ec == std::errc::result_out_of_range) {
			// Valid JSON grammar but not representable as a double: overflow becomes +/-infinity
			// and underflow becomes zero, so callers report it as a non-finite or invalid value.
			result = overflows(start, p_) ? std::numeric_limits<double>::infinity() : 0.0;
			if (*start == '-') result = -result;
		} else if (parsed.ec != std::errc()) {
			return fail("invalid number");
		}
		value.type = JsonValue::Type::Number;
		value.number = result;
		return true;
	}

	// Decimal exponent of the first significant digit is > 0 (overflow) rather than < 0 (underflow).
	static bool overflows(const char* p, const char* end)
	{
		if (p != end && *p == '-') ++p;
		long long position = 0; // decimal exponent of the first significant digit, relative to 10^0
		bool found = false, fraction = false;
		long long integerDigits = 0, leadingFractionZeros = 0;
		for (; p != end && *p != 'e' && *p != 'E'; ++p) {
			if (*p == '.') { fraction = true; continue; }
			if (!found && *p == '0') { if (fraction) ++leadingFractionZeros; continue; }
			found = true;
			if (!fraction) ++integerDigits;
		}
		if (!found) return false;
		position = integerDigits > 0 ? integerDigits - 1 : -(leadingFractionZeros + 1);
		long long exponent = 0;
		if (p != end) {
			++p;
			bool negative = false;
			if (p != end && (*p == '+' || *p == '-')) { negative = *p == '-'; ++p; }
			for (; p != end; ++p) if (exponent < 1000000) exponent = exponent * 10 + (*p - '0');
			if (negative) exponent = -exponent;
		}
		return position + exponent > 0;
	}

	const char* p_;
	const char* end_;
	const char* begin_;
	std::string error_;
};

// ---------------------------------------------------------------------------------------------
// glTF helpers

bool getIndex(const JsonValue* value, std::size_t limit, std::size_t& index)
{
	if (!value || value->type != JsonValue::Type::Number) return false;
	const double n = value->number;
	if (!(n >= 0.0) || n != std::floor(n) || n >= static_cast<double>(limit)) return false;
	index = static_cast<std::size_t>(n);
	return true;
}

bool getVector(const JsonValue* value, std::size_t count, std::array<double, 4>& out)
{
	if (!value || value->type != JsonValue::Type::Array || value->items.size() != count) return false;
	for (std::size_t i = 0; i < count; ++i) {
		const JsonValue& item = value->items[i];
		if (item.type != JsonValue::Type::Number || !std::isfinite(item.number)) return false;
		out[i] = item.number;
	}
	return true;
}

const std::vector<JsonValue>* getArray(const JsonValue& root, const char* key)
{
	const JsonValue* value = root.find(key);
	if (!value || value->type != JsonValue::Type::Array) return nullptr;
	return &value->items;
}

bool startsWithCol(const std::string& name) { return name.compare(0, 4, "COL_") == 0; }

bool meshBounds(const JsonValue& root, std::size_t meshIndex, std::array<double, 3>& minimum,
	std::array<double, 3>& maximum, std::string& error)
{
	const std::vector<JsonValue>* meshes = getArray(root, "meshes");
	const std::vector<JsonValue>* accessors = getArray(root, "accessors");
	const JsonValue& mesh = (*meshes)[meshIndex];
	const JsonValue* primitives = mesh.find("primitives");
	if (!primitives || primitives->type != JsonValue::Type::Array || primitives->items.empty()) {
		error = "has no primitives";
		return false;
	}
	bool first = true;
	for (const JsonValue& primitive : primitives->items) {
		const JsonValue* attributes = primitive.find("attributes");
		std::size_t accessorIndex = 0;
		if (!attributes || !accessors || !getIndex(attributes->find("POSITION"), accessors->size(), accessorIndex)) {
			error = "has a primitive without a valid POSITION accessor";
			return false;
		}
		const JsonValue& accessor = (*accessors)[accessorIndex];
		std::array<double, 4> lo{}, hi{};
		if (!getVector(accessor.find("min"), 3, lo) || !getVector(accessor.find("max"), 3, hi)) {
			error = "has a POSITION accessor without min/max of three finite numbers";
			return false;
		}
		for (std::size_t axis = 0; axis < 3; ++axis) {
			minimum[axis] = first ? lo[axis] : (std::min)(minimum[axis], lo[axis]);
			maximum[axis] = first ? hi[axis] : (std::max)(maximum[axis], hi[axis]);
		}
		first = false;
	}
	return true;
}

bool parseGlb(const unsigned char* bytes, std::size_t size, const unsigned char*& json, std::size_t& jsonSize,
	std::string& error)
{
	if (!bytes || size < 12) { error = "GLB: file shorter than the 12-byte header"; return false; }
	if (readU32(bytes) != glbMagic) { error = "GLB: bad magic (expected 'glTF')"; return false; }
	const std::uint32_t version = readU32(bytes + 4);
	if (version != 2) { error = "GLB: unsupported container version " + std::to_string(version) + " (expected 2)"; return false; }
	const std::uint32_t declared = readU32(bytes + 8);
	if (declared != size) {
		error = "GLB: declared length " + std::to_string(declared) + " does not match data size " + std::to_string(size);
		return false;
	}
	std::size_t offset = 12;
	bool firstChunk = true;
	while (offset < size) {
		if (size - offset < 8) { error = "GLB: truncated chunk header"; return false; }
		const std::uint32_t length = readU32(bytes + offset);
		const std::uint32_t type = readU32(bytes + offset + 4);
		if (length > size - offset - 8) { error = "GLB: chunk length exceeds the remaining data"; return false; }
		if (firstChunk) {
			if (type != chunkJson) { error = "GLB: first chunk is not of type JSON"; return false; }
			if (length > maxJsonBytes) { error = "GLB: JSON chunk exceeds the document size limit"; return false; }
			json = bytes + offset + 8;
			jsonSize = length;
			firstChunk = false;
		}
		offset += 8 + static_cast<std::size_t>(length);
	}
	if (firstChunk) { error = "GLB: missing JSON chunk"; return false; }
	return true;
}

}

bool loadStreetAsset(const unsigned char* bytes, std::size_t size, StreetAsset& output, std::string& error)
{
	std::string message;
	const unsigned char* json = nullptr;
	std::size_t jsonSize = 0;
	if (!parseGlb(bytes, size, json, jsonSize, message)) { error = message; return false; }

	JsonValue root;
	const char* text = reinterpret_cast<const char*>(json);
	JsonParser parser(text, text + jsonSize);
	if (!parser.parseDocument(root, message)) { error = message; return false; }
	if (root.type != JsonValue::Type::Object) { error = "glTF: JSON root is not an object"; return false; }

	const std::vector<JsonValue>* nodes = getArray(root, "nodes");
	if (!nodes) { error = "glTF: no nodes array"; return false; }
	const std::vector<JsonValue>* meshes = getArray(root, "meshes");

	// Which nodes are referenced as children (have a parent)?
	std::vector<bool> hasParent(nodes->size(), false);
	for (const JsonValue& node : *nodes) {
		const JsonValue* children = node.find("children");
		if (!children) continue;
		if (children->type != JsonValue::Type::Array) { error = "glTF: node children is not an array"; return false; }
		for (const JsonValue& child : children->items) {
			std::size_t index = 0;
			if (!getIndex(&child, nodes->size(), index)) { error = "glTF: invalid child node index"; return false; }
			hasParent[index] = true;
		}
	}

	StreetAsset result;
	std::set<std::string> collisionNames;
	for (std::size_t n = 0; n < nodes->size(); ++n) {
		const JsonValue& node = (*nodes)[n];
		if (node.type != JsonValue::Type::Object) { error = "glTF: node " + std::to_string(n) + " is not an object"; return false; }
		std::string name;
		const JsonValue* nameValue = node.find("name");
		if (nameValue) {
			if (nameValue->type != JsonValue::Type::String) { error = "glTF: node " + std::to_string(n) + " name is not a string"; return false; }
			name = nameValue->string;
		}
		const bool collision = startsWithCol(name);
		const JsonValue* meshValue = node.find("mesh");
		if (!collision && !meshValue) continue; // not a mesh node: ignored
		const std::string label = "node '" + name + "' (" + std::to_string(n) + ")";

		std::size_t meshIndex = 0;
		if (!meshValue) { error = label + ": collision node has no mesh"; return false; }
		if (!meshes || !getIndex(meshValue, meshes->size(), meshIndex)) { error = label + ": invalid mesh index"; return false; }
		if (node.find("matrix")) { error = label + ": matrix transforms are not supported"; return false; }
		if (hasParent[n]) { error = label + ": has a parent (nodes must be unparented)"; return false; }
		if (node.find("children")) { error = label + ": has children (nodes must be unparented)"; return false; }

		std::array<double, 4> translation{0.0, 0.0, 0.0, 0.0};
		std::array<double, 4> rotation{0.0, 0.0, 0.0, 1.0};
		std::array<double, 4> scale{1.0, 1.0, 1.0, 0.0};
		if (node.find("translation") && !getVector(node.find("translation"), 3, translation)) {
			error = label + ": translation is not three finite numbers"; return false;
		}
		if (node.find("rotation") && !getVector(node.find("rotation"), 4, rotation)) {
			error = label + ": rotation is not four finite numbers"; return false;
		}
		if (std::fabs(rotation[0]) > rotationTolerance || std::fabs(rotation[1]) > rotationTolerance ||
			std::fabs(rotation[2]) > rotationTolerance || std::fabs(std::fabs(rotation[3]) - 1.0) > rotationTolerance) {
			error = label + ": non-identity rotation (only axis-aligned, unrotated boxes are supported)"; return false;
		}
		if (node.find("scale") && !getVector(node.find("scale"), 3, scale)) {
			error = label + ": scale is not three finite numbers (non-finite scale)"; return false;
		}
		for (std::size_t axis = 0; axis < 3; ++axis) {
			if (!(scale[axis] > 0.0)) { error = label + ": non-positive scale component"; return false; }
		}

		std::array<double, 3> lo{}, hi{};
		if (!meshBounds(root, meshIndex, lo, hi, message)) { error = label + ": mesh " + message; return false; }
		std::array<float, 3> minimum{}, maximum{};
		for (std::size_t axis = 0; axis < 3; ++axis) {
			const double a = translation[axis] + scale[axis] * lo[axis];
			const double b = translation[axis] + scale[axis] * hi[axis];
			minimum[axis] = static_cast<float>(a);
			maximum[axis] = static_cast<float>(b);
			if (!std::isfinite(minimum[axis]) || !std::isfinite(maximum[axis])) {
				error = label + ": bounds are not finite"; return false;
			}
			if (!(minimum[axis] < maximum[axis])) {
				error = label + ": empty bounds (min >= max on axis " + std::to_string(axis) + ")"; return false;
			}
		}

		if (collision) {
			if (!collisionNames.insert(name).second) { error = label + ": duplicate collision name"; return false; }
			result.collisionBoxes.push_back({name, {minimum, maximum}});
		} else {
			result.visualBoxes.push_back({name, minimum, maximum});
		}
	}
	if (result.collisionBoxes.empty()) { error = "glTF: no COL_ collision nodes"; return false; }

	output = std::move(result);
	error.clear();
	return true;
}

bool loadStreetAssetFile(const std::string& path, StreetAsset& output, std::string& error)
{
	std::ifstream file(path, std::ios::binary);
	if (!file) { error = "cannot open '" + path + "'"; return false; }
	file.seekg(0, std::ios::end);
	const std::streamoff length = file.tellg();
	if (length < 0) { error = "cannot read size of '" + path + "'"; return false; }
	if (static_cast<std::uint64_t>(length) > maxFileBytes) { error = "'" + path + "' exceeds the file size limit"; return false; }
	std::vector<unsigned char> bytes(static_cast<std::size_t>(length));
	file.seekg(0, std::ios::beg);
	if (!bytes.empty() && !file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) {
		error = "cannot read '" + path + "'"; return false;
	}
	std::string message;
	if (!loadStreetAsset(bytes.data(), bytes.size(), output, message)) { error = "'" + path + "': " + message; return false; }
	error.clear();
	return true;
}

}
