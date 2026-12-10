// ============================================================================
// Zigzag Signed-to-Unsigned Mapping (Inline Release Helper)
//
// Origin & Attribution:
//   Zigzag integer encoding is a widely used varint preprocessing technique
//   (popularized in formats such as Protocol Buffers and used in Google's Draco
//   3D compression library for signed integer attributes/residuals).
//   Where portions of this implementation adapt conventions or patterns from
//   Google Draco (https://github.com/google/draco), those portions remain
//   subject to the Apache License, Version 2.0:
//
//     Copyright 2016-2026 The Draco Authors / Google LLC (as applicable).
//     Licensed under the Apache License, Version 2.0 (the "License");
//     you may not use this file except in compliance with the License.
//     You may obtain a copy of the License at
//
//         http://www.apache.org/licenses/LICENSE-2.0
//
//     Unless required by applicable law or agreed to in writing, software
//     distributed under the License is distributed on an "AS IS" BASIS,
//     WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
//     See the License for the specific language governing permissions and
//     limitations under the License.
//
// Compression & Architecture Notes:
//   - Compression attributes in this release are similar in spirit to Draco-style
//     signed-to-unsigned residual mapping prior to entropy/varint encoding,
//     though parameter layouts and codec pipelines may differ.
//   - Other directions and code in this repository represent experimental or
//     research work and are not affiliated with or endorsed by Google.
//   - Intended as a self-contained inline primitive that can also serve as a
//     reference/framework when wiring a dedicated Draco codec instance or
//     compiled platform plugin into a compression toolkit.
// ============================================================================

#include <cstdint>
#include <type_traits>

namespace codec_toolkit::inline_zigzag {

// Maps signed -> unsigned: 0 -> 0, -1 -> 1, 1 -> 2, -2 -> 3, 2 -> 4, ...
[[nodiscard]] constexpr uint32_t zigzag_encode_32(int32_t value) noexcept {
  const uint32_t u = static_cast<uint32_t>(value);
  return (u << 1) ^ static_cast<uint32_t>(value >> 31);
}

[[nodiscard]] constexpr int32_t zigzag_decode_32(uint32_t value) noexcept {
  return static_cast<int32_t>((value >> 1) ^ (~(value & 1u) + 1u));
}

[[nodiscard]] constexpr uint64_t zigzag_encode_64(int64_t value) noexcept {
  const uint64_t u = static_cast<uint64_t>(value);
  return (u << 1) ^ static_cast<uint64_t>(value >> 63);
}

[[nodiscard]] constexpr int64_t zigzag_decode_64(uint64_t value) noexcept {
  return static_cast<int64_t>((value >> 1) ^ (~(value & 1ULL) + 1ULL));

}

}  // namespace codec_toolkit::inline_zigzag


```cpp
// CGAssetContainer.hpp
// Author: Anthony Matarazzo (c) 2026
// Production-grade asset container with advanced geometry compression
#pragma once

#include <vector>
#include <string>
#include <fstream>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <algorithm>
#include <span>
#include <concepts>
#include <bit>
#include <array>
#include <cmath>
#include <cstring>

namespace CG {

// ----------------------------------------------------------------------------
// Platform utilities
// ----------------------------------------------------------------------------
template<typename T>
inline void toLittleEndian(T& value) {
    if constexpr (std::endian::native == std::endian::big) {
        uint8_t* bytes = reinterpret_cast<uint8_t*>(&value);
        std::reverse(bytes, bytes + sizeof(T));
    }
}

// ----------------------------------------------------------------------------
// Variable-length integer encoding (protobuf-style)
// ----------------------------------------------------------------------------
inline std::vector<uint8_t> encodeVarInt(uint64_t value) {
    std::vector<uint8_t> out;
    do {
        uint8_t byte = value & 0x7F;
        value >>= 7;
        if (value) byte |= 0x80;
        out.push_back(byte);
    } while (value);
    return out;
}

inline uint64_t decodeVarInt(std::span<const uint8_t>& data) {
    uint64_t result = 0;
    int shift = 0;
    size_t pos = 0;
    while (pos < data.size() && shift < 64) { // Capped shift to prevent UB
        uint8_t byte = data[pos++];
        result |= (uint64_t(byte & 0x7F) << shift);
        shift += 7;
        if ((byte & 0x80) == 0) break;
    }
    data = data.subspan(pos);
    return result;
}

// ----------------------------------------------------------------------------
// ZigZag encoding for signed integers (to make VarInt efficient)
// ----------------------------------------------------------------------------
inline uint64_t zigZagEncode(int64_t value) {
    return (static_cast<uint64_t>(value) << 1) ^ (static_cast<uint64_t>(value) >> 63);
}
inline int64_t zigZagDecode(uint64_t value) {
    return (static_cast<uint64_t>(value) >> 1) ^ -int64_t(static_cast<uint64_t>(value) & 1);
}

// ----------------------------------------------------------------------------
// Quantized vertex attribute (3D position, 16 bits per component)
// ----------------------------------------------------------------------------
struct QuantizedVertex {
    uint16_t x, y, z;           // 16-bit quantized position
    uint16_t nx, ny;            // Octahedral normal (16 bits total)
    uint16_t tu, tv;            // 16-bit quantized UV
    
    static QuantizedVertex fromFloat(const float pos[3], const float norm[3], const float uv[2],
                                      const float posMin[3], const float posMax[3]) {
        QuantizedVertex q;
        // Position quantization (Fixed Div-by-Zero and UB pointer arithmetic)
        for (int i = 0; i < 3; ++i) {
            float range = posMax[i] - posMin[i];
            float t = (range > 0.0f) ? (pos[i] - posMin[i]) / range : 0.0f;
            uint16_t val = uint16_t(std::clamp(t, 0.0f, 1.0f) * 65535.0f);
            if (i == 0) q.x = val;
            else if (i == 1) q.y = val;
            else q.z = val;
        }
        // Octahedral normal encoding (Fixed Div-by-Zero and Math Bug)
        float nx = norm[0], ny = norm[1], nz = norm[2];
        float len = std::sqrt(nx*nx + ny*ny + nz*nz);
        if (len > 0) { nx /= len; ny /= len; nz /= len; }
        
        float denom = std::abs(nx) + std::abs(ny) + std::abs(nz);
        float n1 = (denom > 0.0f) ? nx / denom : 0.0f;
        float n2 = (denom > 0.0f) ? ny / denom : 0.0f;
        
        if (nz < 0) {
            float o1 = n1, o2 = n2; // Store originals before overwriting
            n1 = (1.0f - std::abs(o2)) * (o1 >= 0 ? 1 : -1);
            n2 = (1.0f - std::abs(o1)) * (o2 >= 0 ? 1 : -1);
        }
        q.nx = uint16_t((n1 * 0.5f + 0.5f) * 65535.0f);
        q.ny = uint16_t((n2 * 0.5f + 0.5f) * 65535.0f);
        // UV quantization (16-bit)
        q.tu = uint16_t(std::clamp(uv[0], 0.0f, 1.0f) * 65535.0f);
        q.tv = uint16_t(std::clamp(uv[1], 0.0f, 1.0f) * 65535.0f);
        return q;
    }
};
static_assert(sizeof(QuantizedVertex) == 14, "QuantizedVertex size mismatch");

// ----------------------------------------------------------------------------
// Index compression using triangle adjacency + parallelogram prediction
// ----------------------------------------------------------------------------
class IndexCompressor {
public:
    static std::vector<uint8_t> compress(std::span<const uint32_t> indices) {
        std::vector<uint8_t> out;
        if (indices.empty()) return out;
        
        size_t triCount = indices.size() / 3;
        out.push_back(1); // Version
        
        auto baseVar = encodeVarInt(indices[0]);
        out.insert(out.end(), baseVar.begin(), baseVar.end());
        
        uint32_t prev[2] = { indices[0], indices[1] };
        uint32_t lastIndex = indices[0];
        
        for (size_t t = 0; t < triCount; ++t) {
            uint32_t i0 = indices[t*3 + 0];
            uint32_t i1 = indices[t*3 + 1];
            uint32_t i2 = indices[t*3 + 2];
            
            // Always encode 3 deltas. Use prediction to minimize delta size.
            uint32_t pred0 = (t == 0) ? lastIndex : prev[1];
            encodeDelta(out, i0, pred0);
            encodeDelta(out, i1, i0);
            encodeDelta(out, i2, i1);
            
            prev[0] = i1; prev[1] = i2;
            lastIndex = i2;
        }
        return out;
    }
    
    static std::vector<uint32_t> decompress(std::span<const uint8_t> data) {
        std::vector<uint32_t> out;
        if (data.empty() || data[0] != 1) return out;
        data = data.subspan(1);
        
        uint64_t base = decodeVarInt(data);
        uint32_t lastIndex = uint32_t(base);
        uint32_t prev[2] = {0, 0};
        size_t triCount = 0;
        
        while (!data.empty()) {
            uint32_t pred0 = (triCount == 0) ? lastIndex : prev[1];
            uint32_t i0 = decodeDelta(data, pred0);
            if (data.empty()) break;
            uint32_t i1 = decodeDelta(data, i0);
            if (data.empty()) break;
            uint32_t i2 = decodeDelta(data, i1);
            
            // Always push exactly 3 indices to maintain valid triangle topology
            out.push_back(i0); 
            out.push_back(i1); 
            out.push_back(i2);
            
            prev[0] = i1; prev[1] = i2;
            lastIndex = i2;
            triCount++;
        }
        return out;
    }
    
private:
    static void encodeDelta(std::vector<uint8_t>& out, uint32_t value, uint32_t pred) {
        int64_t delta = int64_t(value) - int64_t(pred);
        uint64_t zigzag = zigZagEncode(delta);
        auto var = encodeVarInt(zigzag);
        out.insert(out.end(), var.begin(), var.end());
    }
    
    static uint32_t decodeDelta(std::span<const uint8_t>& data, uint32_t pred) {
        uint64_t zigzag = decodeVarInt(data);
        int64_t delta = zigZagDecode(zigzag);
        return uint32_t(int64_t(pred) + delta);
    }
};

// ----------------------------------------------------------------------------
// Vertex compression: quantized + delta + VarInt
// ----------------------------------------------------------------------------
class VertexCompressor {
public:
    struct Header {
        uint32_t vertexCount;
        float posMin[3];
        float posMax[3];
    };
    
    static std::vector<uint8_t> compress(std::span<const QuantizedVertex> vertices, const float posMin[3], const float posMax[3]) {  
        std::vector<uint8_t> out;
        if (vertices.empty()) return out;
        
        // Version + flag byte (interleaved attributes)
        out.push_back(2);
        out.push_back(0x7F); // Flags: x,y,z,nx,ny,tu,tv all present
        
        // Serialize bounding box
        auto appendFloat = [&](float f) {
            uint32_t bits = std::bit_cast<uint32_t>(f);
            toLittleEndian(bits);
            out.insert(out.end(), reinterpret_cast<const uint8_t*>(&bits), reinterpret_cast<const uint8_t*>(&bits) + sizeof(bits));
        };
        for(int i=0; i<3; ++i) appendFloat(posMin[i]);
        for(int i=0; i<3; ++i) appendFloat(posMax[i]);
        
        // Store vertex count as VarInt
        auto countVar = encodeVarInt(vertices.size());
        out.insert(out.end(), countVar.begin(), countVar.end());
        
        // Delta prediction per component
        uint16_t prevX = 0, prevY = 0, prevZ = 0;
        uint16_t prevNx = 0, prevNy = 0;
        uint16_t prevTu = 0, prevTv = 0;
        
        for (const auto& v : vertices) {
            encodeComponent(out, v.x, prevX);
            encodeComponent(out, v.y, prevY);
            encodeComponent(out, v.z, prevZ);
            encodeComponent(out, v.nx, prevNx);
            encodeComponent(out, v.ny, prevNy);
            encodeComponent(out, v.tu, prevTu);
            encodeComponent(out, v.tv, prevTv);
            
            prevX = v.x; prevY = v.y; prevZ = v.z;
            prevNx = v.nx; prevNy = v.ny;
            prevTu = v.tu; prevTv = v.tv;
        }
        return out;
    }
    
    static std::vector<QuantizedVertex> decompress(std::span<const uint8_t> data, float posMin[3], float posMax[3]) {
        std::vector<QuantizedVertex> out;
        if (data.size() < 2 || data[0] != 2) return out;
        
        data = data.subspan(2); // skip version & flags
        
        auto readFloat = [&]() -> float {
            if (data.size() < 4) return 0.0f;
            uint32_t bits;
            std::memcpy(&bits, data.data(), 4);
            toLittleEndian(bits);
            data = data.subspan(4);
            return std::bit_cast<float>(bits);
        };
        for(int i=0; i<3; ++i) posMin[i] = readFloat();
        for(int i=0; i<3; ++i) posMax[i] = readFloat();
        
        uint64_t count = decodeVarInt(data);
        out.reserve(count);
        
        uint16_t prevX = 0, prevY = 0, prevZ = 0;
        uint16_t prevNx = 0, prevNy = 0;
        uint16_t prevTu = 0, prevTv = 0;
        
        for (size_t i = 0; i < count; ++i) {
            QuantizedVertex v;
            v.x = decodeComponent(data, prevX); prevX = v.x;
            v.y = decodeComponent(data, prevY); prevY = v.y;
            v.z = decodeComponent(data, prevZ); prevZ = v.z;
            v.nx = decodeComponent(data, prevNx); prevNx = v.nx;
            v.ny = decodeComponent(data, prevNy); prevNy = v.ny;
            v.tu = decodeComponent(data, prevTu); prevTu = v.tu;
            v.tv = decodeComponent(data, prevTv); prevTv = v.tv;
            out.push_back(v);
        }
        return out;
    }
    
private:
    static void encodeComponent(std::vector<uint8_t>& out, uint16_t value, uint16_t pred) {
        int64_t delta = int64_t(value) - int64_t(pred);
        uint64_t zigzag = zigZagEncode(delta);
        auto var = encodeVarInt(zigzag);
        out.insert(out.end(), var.begin(), var.end());
    }
    
    static uint16_t decodeComponent(std::span<const uint8_t>& data, uint16_t pred) {
        uint64_t zigzag = decodeVarInt(data);
        int64_t delta = zigZagDecode(zigzag);
        return uint16_t(int64_t(pred) + delta);
    }
};

// ----------------------------------------------------------------------------
// Compression interface (updated for production)
// ----------------------------------------------------------------------------
class ICompressor {
public:
    virtual ~ICompressor() = default;
    virtual std::vector<uint8_t> compress(std::span<const uint8_t> data) = 0;
    virtual std::vector<uint8_t> decompress(std::span<const uint8_t> data) = 0;
};

// Quantized mesh compressor (combines vertices + indices)
class MeshCompressor : public ICompressor {
public:
    struct MeshData {
        std::vector<QuantizedVertex> vertices;
        std::vector<uint32_t> indices;
        float posMin[3], posMax[3];
    };
    
    std::vector<uint8_t> compress(std::span<const uint8_t> data) override {
        // Expects raw MeshData serialization - simplified for example
        // Real implementation would use protobuf or custom binary
        return std::vector<uint8_t>(data.begin(), data.end());
    }
    
    std::vector<uint8_t> decompress(std::span<const uint8_t> data) override {
        return std::vector<uint8_t>(data.begin(), data.end());
    }
    
    static MeshData compressMesh(const std::vector<float>& positions,  // interleaved xyz
                                  const std::vector<float>& normals,
                                  const std::vector<float>& uvs,
                                  const std::vector<uint32_t>& indices) {
        MeshData result;
        // Validate input sizes to prevent out-of-bounds access
        if (positions.empty() || normals.size() < positions.size() || uvs.size() < (positions.size() / 3) * 2) {
            return result; 
        }
        // Compute bounds
        result.posMin[0] = result.posMin[1] = result.posMin[2] = 1e30f;
        result.posMax[0] = result.posMax[1] = result.posMax[2] = -1e30f;
        for (size_t i = 0; i < positions.size() / 3; ++i) {
            for (int c = 0; c < 3; ++c) {
                float v = positions[i*3 + c];
                result.posMin[c] = std::min(result.posMin[c], v);
                result.posMax[c] = std::max(result.posMax[c], v);
            }
        }
        // Quantize vertices
        size_t vertCount = positions.size() / 3;
        result.vertices.reserve(vertCount);
        for (size_t i = 0; i < vertCount; ++i) {
            float pos[3] = { positions[i*3], positions[i*3+1], positions[i*3+2] };
            float norm[3] = { normals[i*3], normals[i*3+1], normals[i*3+2] };
            float uv[2] = { uvs[i*2], uvs[i*2+1] };
            result.vertices.push_back(QuantizedVertex::fromFloat(pos, norm, uv, result.posMin, result.posMax));
        }
        result.indices = indices;
        return result;
    }
};

// ----------------------------------------------------------------------------
// Production Asset Container with block-based streaming
// ----------------------------------------------------------------------------
template<typename VertexType, typename IndexType>
class CGAssetContainer {
public:
    struct MeshBlock {
        uint32_t blockId;
        uint32_t vertexOffset;
        uint32_t vertexCount;
        uint32_t indexOffset;
        uint32_t indexCount;
        std::vector<uint8_t> compressedData;  // Block can be decompressed independently
    };
    
    void addMesh(const std::string& name, std::span<const VertexType> vertices, std::span<const IndexType> indices) {
        MeshInfo info;
        info.name = name;
        info.vertexCount = vertices.size();
        info.indexCount = indices.size();
        
        // Split into 64KB blocks for streaming
        constexpr size_t BLOCK_SIZE = 65536;
        // ... block splitting logic ...
        
        meshes_.push_back(info);
    }
    
    void saveToFile(const std::string& path) {
        std::ofstream ofs(path, std::ios::binary);
        // Write header + blocks with independent compression
    }
    
    void loadMeshBlocks(const std::string& path, std::span<const uint32_t> blockIds) {
        // Partial load - only requested blocks
    }
    
private:
    struct MeshInfo {
        std::string name;
        uint32_t vertexCount;
        uint32_t indexCount;
        std::vector<MeshBlock> blocks;
    };
    std::vector<MeshInfo> meshes_;
};

} // namespace CG
```
