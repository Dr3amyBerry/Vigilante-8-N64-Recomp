// Models of other programs for the editor of cars. The files can come from any place, so nothing in them is trusted.

#include "v8_car.h"

#define CGLTF_IMPLEMENTATION
#include "cgltf.h"
#include "ufbx.h"
#include "miniz.h"

#include <cstdlib>
#include <cstring>
#include <memory>
#include <unordered_map>

namespace v8::car {
    // A phone has to be able to open it. The editor leaves only some thousands of triangles.
    constexpr size_t kMostFaces = 600000, kMostPoints = 2000000, kMostParts = 4000;
    constexpr size_t kMostZip = 192 * 1024 * 1024, kMostEntry = 96 * 1024 * 1024;
    static const char* const kTooMany = "the model is too heavy: it has more than 600000 triangles";

    static std::string last_name(std::string path) { return path.substr(path.find_last_of("/\\") + 1); }

    std::string open_zip(const std::string& data, Files& files) {
        mz_zip_archive zip{};
        if (!mz_zip_reader_init_mem(&zip, data.data(), data.size(), 0)) return "the .zip can't be opened";
        std::string problem;
        size_t total = 0;
        const mz_uint count = mz_zip_reader_get_num_files(&zip);
        if (count > 5000) problem = "the .zip has too many files";
        for (mz_uint i = 0; i < count && problem.empty(); i++) {
            mz_zip_archive_file_stat info;
            if (!mz_zip_reader_file_stat(&zip, i, &info) || info.m_is_directory || !info.m_is_supported) continue;
            // Only the name: its folders can't take us anywhere.
            const std::string name = last_name(info.m_filename);
            if (name.empty() || name[0] == '.' || files.count(name) != 0) continue;
            if (info.m_uncomp_size > kMostEntry || (total += size_t(info.m_uncomp_size)) > kMostZip) { problem = "what is inside the .zip is too big"; break; }
            std::string content(size_t(info.m_uncomp_size), '\0');
            if (mz_zip_reader_extract_to_mem(&zip, i, content.data(), content.size(), 0)) files.emplace(name, std::move(content));
        }
        mz_zip_reader_end(&zip);
        return problem.empty() && files.empty() ? "the .zip has nothing that can be read" : problem;
    }

    std::string make_zip(const Files& files) {
        mz_zip_archive zip{};
        std::string data;
        if (!mz_zip_writer_init_heap(&zip, 0, 65536)) return data;
        bool done = true;
        for (const auto& [name, content] : files) done = done && mz_zip_writer_add_mem(&zip, name.c_str(), content.data(), content.size(), 6);
        void* made = nullptr;
        size_t size = 0;
        if (done && mz_zip_writer_finalize_heap_archive(&zip, &made, &size)) data.assign(static_cast<const char*>(made), size);
        mz_free(made);
        mz_zip_writer_end(&zip);
        return data;
    }

    // Points in the same place are the same one, which is what tells how round an edge is.
    static void join_points(Model& model) {
        struct Hash { size_t operator()(const std::array<float, 3>& p) const { size_t h = 0; for (float v : p) h = h * 0x100000001B3 ^ std::hash<float>()(v); return h; } };
        std::unordered_map<std::array<float, 3>, int, Hash> known;
        for (Face& face : model.faces) for (int k = 0; k < 3; k++) {
            const Vec p = face.c[k].p;
            face.point[k] = known.emplace(std::array<float, 3>{ p.x, p.y, p.z }, int(known.size())).first->second;
        }
        model.points = known.size();
    }

    static bool usable(const Face& face) {
        for (const Corner& c : face.c) if (!(std::abs(c.p.x) + std::abs(c.p.y) + std::abs(c.p.z) < 1e9f)) return false;
        return true;
    }

    // ---------- glTF ----------

    static std::string read_gltf(const std::string& data, const Reader& find, Model& model, Files& images) {
        cgltf_options options{};
        options.file.user_data = const_cast<Reader*>(&find);
        options.file.read = [](const cgltf_memory_options*, const cgltf_file_options* file, const char* path, cgltf_size* size, void** out) {
            std::string content;
            if (!(*static_cast<const Reader*>(file->user_data))(last_name(path), content)) return cgltf_result_file_not_found;
            if (*size > content.size()) return cgltf_result_data_too_short;
            *out = std::malloc(std::max<size_t>(content.size(), 1));
            if (*out == nullptr) return cgltf_result_out_of_memory;
            std::memcpy(*out, content.data(), content.size());
            if (*size == 0) *size = content.size();
            return cgltf_result_success;
        };
        options.file.release = [](const cgltf_memory_options*, const cgltf_file_options*, void* content) { std::free(content); };
        cgltf_data* raw = nullptr;
        if (cgltf_parse(&options, data.data(), data.size(), &raw) != cgltf_result_success) return "the glTF file isn't valid";
        const std::unique_ptr<cgltf_data, decltype(&cgltf_free)> file(raw, cgltf_free);
        for (size_t i = 0; i < file->extensions_required_count; i++) {
            const std::string name = file->extensions_required[i];
            if (name == "KHR_draco_mesh_compression" || name == "EXT_meshopt_compression") return "it's a compressed glTF. Export it again without compression";
        }
        for (size_t i = 0; i < file->buffers_count; i++) if (file->buffers[i].size > kMostZip) return "the glTF file is too big";
        if (cgltf_load_buffers(&options, raw, "") != cgltf_result_success) return "a file of the glTF is missing. Use a .glb, or a .zip with everything";
        if (cgltf_validate(raw) != cgltf_result_success) return "the glTF file isn't valid";

        const auto picture = [&](const cgltf_image* image) -> std::string {
            if (image == nullptr) return {};
            const std::string name = "image" + std::to_string(image - file->images);
            if (images.count(name) != 0) return name;
            std::string content;
            if (image->buffer_view != nullptr) {
                const uint8_t* bytes = cgltf_buffer_view_data(image->buffer_view);
                if (bytes != nullptr) content.assign(reinterpret_cast<const char*>(bytes), image->buffer_view->size);
            } else if (image->uri != nullptr && std::strncmp(image->uri, "data:", 5) == 0) {
                const char* comma = std::strchr(image->uri, ',');
                if (comma == nullptr) return {};
                size_t length = std::strlen(comma + 1);
                while (length > 0 && comma[length] == '=') length--;
                void* bytes = nullptr;
                const size_t size = length * 3 / 4;
                if (size == 0 || cgltf_load_buffer_base64(&options, size, comma + 1, &bytes) != cgltf_result_success) return {};
                content.assign(static_cast<const char*>(bytes), size);
                std::free(bytes);
            } else if (image->uri != nullptr) {
                std::vector<char> uri(image->uri, image->uri + std::strlen(image->uri) + 1);
                cgltf_decode_uri(uri.data());
                find(last_name(uri.data()), content);
            }
            images[name] = std::move(content);
            return name;
        };

        const auto screen = [](float linear) { return std::isfinite(linear) ? std::pow(std::clamp(linear, 0.0f, 1.0f), 1.0f / 2.2f) : 1.0f; };
        std::vector<cgltf_texture_transform> moves(1);
        moves[0].scale[0] = moves[0].scale[1] = 1.0f;
        std::vector<int> sets(1);
        model.materials.assign(1, {});
        for (size_t i = 0; i < file->materials_count; i++) {
            const cgltf_material& from = file->materials[i];
            Material to;
            to.name = from.name != nullptr ? from.name : "material" + std::to_string(i);
            const bool old = !from.has_pbr_metallic_roughness && from.has_pbr_specular_glossiness;
            const cgltf_texture_view& view = old ? from.pbr_specular_glossiness.diffuse_texture : from.pbr_metallic_roughness.base_color_texture;
            const float* factor = old ? from.pbr_specular_glossiness.diffuse_factor : from.pbr_metallic_roughness.base_color_factor;
            for (int k = 0; k < 3; k++) to.color[k] = screen(factor[k]);
            to.tint = true;
            if (view.texture != nullptr) to.image = picture(view.texture->image);
            // The console draws everything solid, so a glass is dark.
            const bool glass = (from.has_transmission && from.transmission.transmission_factor > 0.5f) || (from.alpha_mode == cgltf_alpha_mode_blend && factor[3] < 0.7f);
            if (glass) for (int k = 0; k < 3; k++) to.color[k] = to.color[k] * 0.12f + (k == 2 ? 0.1f : 0.07f);
            cgltf_texture_transform move{};
            move.scale[0] = move.scale[1] = 1.0f;
            if (view.has_transform) move = view.transform;
            moves.push_back(move);
            sets.push_back(view.has_transform && view.transform.has_texcoord ? view.transform.texcoord : view.texcoord);
            model.materials.push_back(std::move(to));
        }

        for (size_t n = 0; n < file->nodes_count; n++) {
            const cgltf_node& node = file->nodes[n];
            if (node.mesh == nullptr) continue;
            const cgltf_node* root = &node;
            int depth = 0;
            while (root->parent != nullptr && depth++ < 200) root = root->parent;
            if (root->parent != nullptr) return "the glTF file isn't valid";
            if (file->scene != nullptr && std::find(file->scene->nodes, file->scene->nodes + file->scene->nodes_count, root) == file->scene->nodes + file->scene->nodes_count) continue;
            float m[16];
            cgltf_node_transform_world(&node, m);
            const Vec x{ m[0], m[1], m[2] }, y{ m[4], m[5], m[6] }, z{ m[8], m[9], m[10] }, w{ m[12], m[13], m[14] };
            const Vec nx = cross(y, z), ny = cross(z, x), nz = cross(x, y); // For the normals
            const float mirror = dot(x, nx) < 0.0f ? -1.0f : 1.0f;
            const std::string name = node.name != nullptr ? node.name : node.mesh->name != nullptr ? node.mesh->name : "";
            for (size_t p = 0; p < node.mesh->primitives_count; p++) {
                const cgltf_primitive& part = node.mesh->primitives[p];
                if (part.has_draco_mesh_compression) return "it's a compressed glTF. Export it again without compression";
                if (part.type != cgltf_primitive_type_triangles && part.type != cgltf_primitive_type_triangle_strip && part.type != cgltf_primitive_type_triangle_fan) continue;
                const int material = part.material != nullptr ? int(part.material - file->materials) + 1 : 0;
                const cgltf_accessor *points = nullptr, *normals = nullptr, *places = nullptr;
                for (size_t a = 0; a < part.attributes_count; a++) {
                    const cgltf_attribute& attribute = part.attributes[a];
                    if (attribute.type == cgltf_attribute_type_position && attribute.data->type == cgltf_type_vec3) points = attribute.data;
                    if (attribute.type == cgltf_attribute_type_normal && attribute.data->type == cgltf_type_vec3) normals = attribute.data;
                    if (attribute.type == cgltf_attribute_type_texcoord && attribute.data->type == cgltf_type_vec2 && attribute.index == sets[material]) places = attribute.data;
                }
                if (points == nullptr) continue;
                const size_t count = points->count, corners = part.indices != nullptr ? part.indices->count : count;
                if (count > kMostPoints || corners > kMostFaces * 3) return kTooMany;
                std::vector<float> p3(count * 3), n3, t2;
                if (cgltf_accessor_unpack_floats(points, p3.data(), p3.size()) == 0) continue;
                if (normals != nullptr && normals->count == count) { n3.resize(count * 3); if (cgltf_accessor_unpack_floats(normals, n3.data(), n3.size()) == 0) n3.clear(); }
                if (places != nullptr && places->count == count) { t2.resize(count * 2); if (cgltf_accessor_unpack_floats(places, t2.data(), t2.size()) == 0) t2.clear(); }
                if (model.parts.size() < kMostParts) model.parts.push_back({ name, model.materials[material].name });
                const auto vertex = [&](size_t i) { return part.indices != nullptr ? cgltf_accessor_read_index(part.indices, i) : i; };
                const size_t triangles = part.type == cgltf_primitive_type_triangles ? corners / 3 : corners < 3 ? 0 : corners - 2;
                const cgltf_texture_transform& move = moves[material];
                for (size_t t = 0; t < triangles; t++) {
                    size_t at[3] = { t * 3, t * 3 + 1, t * 3 + 2 };
                    if (part.type == cgltf_primitive_type_triangle_strip) { at[0] = t; at[1] = t + 1 + t % 2; at[2] = t + 2 - t % 2; }
                    if (part.type == cgltf_primitive_type_triangle_fan) { at[0] = 0; at[1] = t + 1; at[2] = t + 2; }
                    if (mirror < 0.0f) std::swap(at[1], at[2]);
                    Face face;
                    face.material = material;
                    face.part = int(model.parts.size()) - 1;
                    face.normals = !n3.empty();
                    bool valid = true;
                    for (int k = 0; k < 3 && valid; k++) {
                        const size_t v = vertex(at[k]);
                        if (v >= count) { valid = false; break; }
                        Corner& c = face.c[k];
                        const Vec moved = x * p3[v * 3] + y * p3[v * 3 + 1] + z * p3[v * 3 + 2] + w;
                        c.p = { -moved.x, moved.y, -moved.z }; // A glTF looks towards +Z
                        if (face.normals) {
                            const Vec turned = (nx * n3[v * 3] + ny * n3[v * 3 + 1] + nz * n3[v * 3 + 2]) * mirror;
                            c.n = unit({ -turned.x, turned.y, -turned.z });
                        }
                        if (!t2.empty()) {
                            const float u = t2[v * 2] * move.scale[0], up = t2[v * 2 + 1] * move.scale[1], sine = std::sin(move.rotation), cosine = std::cos(move.rotation);
                            c.u = u * cosine + up * sine + move.offset[0];
                            c.v = 1.0f - (up * cosine - u * sine + move.offset[1]);
                        }
                    }
                    if (!valid || !usable(face)) continue;
                    if (model.faces.size() >= kMostFaces) return kTooMany;
                    model.faces.push_back(face);
                }
            }
        }
        return {};
    }

    // ---------- FBX ----------

    static std::string read_fbx(const std::string& data, const Reader& find, Model& model, Files& images) {
        ufbx_load_opts options{};
        options.temp_allocator.memory_limit = options.result_allocator.memory_limit = 768ull * 1024 * 1024;
        options.ignore_animation = true;
        options.generate_missing_normals = true;
        options.target_axes = ufbx_axes_right_handed_y_up;
        options.file_format = UFBX_FILE_FORMAT_FBX;
        ufbx_error error;
        const std::unique_ptr<ufbx_scene, decltype(&ufbx_free_scene)> scene(ufbx_load_memory(data.data(), data.size(), &options, &error), ufbx_free_scene);
        if (scene == nullptr) return error.type == UFBX_ERROR_MEMORY_LIMIT ? "the FBX file is too big" : "the FBX file can't be read. Export it as .glb or .obj";
        const auto text = [](ufbx_string s) { return std::string(s.data, s.length); };

        model.materials.assign(1, {});
        for (size_t i = 0; i < scene->materials.count; i++) {
            const ufbx_material& from = *scene->materials.data[i];
            Material to;
            to.name = text(from.name);
            const ufbx_material_map& map = from.pbr.base_color.texture != nullptr || from.fbx.diffuse_color.texture == nullptr ? from.pbr.base_color : from.fbx.diffuse_color;
            if (map.has_value) for (int k = 0; k < 3; k++) to.color[k] = float(std::clamp(map.value_vec3.v[k], 0.0, 1.0));
            if (const ufbx_texture* texture = map.texture; texture != nullptr) {
                if (texture->type != UFBX_TEXTURE_FILE && texture->file_textures.count > 0) texture = texture->file_textures.data[0];
                const std::string name = "image" + std::to_string(texture->typed_id);
                if (images.count(name) == 0) {
                    std::string content(static_cast<const char*>(texture->content.data), texture->content.data != nullptr ? texture->content.size : 0);
                    for (const ufbx_string& path : { texture->relative_filename, texture->filename, texture->absolute_filename }) if (content.empty()) find(last_name(text(path)), content);
                    images[name] = std::move(content);
                }
                to.image = name;
            }
            model.materials.push_back(std::move(to));
        }

        std::vector<uint32_t> triangles;
        for (size_t n = 0; n < scene->nodes.count; n++) {
            const ufbx_node& node = *scene->nodes.data[n];
            const ufbx_mesh* mesh = node.mesh;
            if (mesh == nullptr || !node.visible) continue;
            if (mesh->num_triangles > kMostFaces) return kTooMany;
            const ufbx_matrix normals = ufbx_matrix_for_normals(&node.geometry_to_world);
            const bool mirror = ufbx_matrix_determinant(&node.geometry_to_world) < 0.0;
            triangles.resize(mesh->max_face_triangles * 3);
            std::map<int, int> parts;
            for (size_t f = 0; f < mesh->faces.count; f++) {
                int material = 0;
                if (f < mesh->face_material.count) {
                    const uint32_t slot = mesh->face_material.data[f];
                    const ufbx_material* used = slot < node.materials.count ? node.materials.data[slot] : slot < mesh->materials.count ? mesh->materials.data[slot] : nullptr;
                    if (used != nullptr) material = int(used->typed_id) + 1;
                }
                if (material >= int(model.materials.size())) material = 0;
                const auto [part, is_new] = parts.emplace(material, int(model.parts.size()));
                if (is_new) {
                    if (model.parts.size() >= kMostParts) part->second = int(kMostParts) - 1;
                    else model.parts.push_back({ text(node.name), model.materials[material].name });
                }
                const uint32_t count = ufbx_triangulate_face(triangles.data(), triangles.size(), mesh, mesh->faces.data[f]);
                for (uint32_t t = 0; t < count; t++) {
                    Face face;
                    face.material = material;
                    face.part = part->second;
                    face.normals = mesh->vertex_normal.exists;
                    for (int k = 0; k < 3; k++) {
                        const uint32_t i = triangles[t * 3 + (mirror && k > 0 ? 3 - k : k)];
                        const ufbx_vec3 p = ufbx_transform_position(&node.geometry_to_world, ufbx_get_vertex_vec3(&mesh->vertex_position, i));
                        face.c[k].p = { -float(p.x), float(p.y), -float(p.z) }; // It looks towards +Z, too
                        if (face.normals) {
                            const ufbx_vec3 q = ufbx_transform_direction(&normals, ufbx_get_vertex_vec3(&mesh->vertex_normal, i));
                            face.c[k].n = unit({ -float(q.x), float(q.y), -float(q.z) });
                        }
                        if (mesh->vertex_uv.exists) {
                            const ufbx_vec2 uv = ufbx_get_vertex_vec2(&mesh->vertex_uv, i);
                            face.c[k].u = float(uv.x);
                            face.c[k].v = float(uv.y);
                        }
                    }
                    if (!usable(face)) continue;
                    if (model.faces.size() >= kMostFaces) return kTooMany;
                    model.faces.push_back(face);
                }
            }
        }
        return {};
    }

    std::string import_model(const std::string& name, const std::string& data, const Reader& find, Model& model, Files& images) {
        const std::string low = lower(name);
        const auto ends = [&](const char* kind) { const size_t size = std::strlen(kind); return low.size() > size && low.compare(low.size() - size, size, kind) == 0; };
        std::string problem;
        model = {};
        if (data.compare(0, 4, "glTF") == 0 || ends(".glb") || ends(".gltf")) problem = read_gltf(data, find, model, images);
        else if (data.compare(0, 18, "Kaydara FBX Binary") == 0 || ends(".fbx")) problem = read_fbx(data, find, model, images);
        else if (ends(".obj")) {
            const Reader read = [&](const std::string& wanted, std::string& content) {
                if (wanted == name) { content = data; return true; }
                return find(last_name(wanted), content);
            };
            problem = read_obj(read, name, kMostPoints, kMostFaces, model);
            for (Material& material : model.materials) {
                if (material.image.empty()) continue;
                material.image = last_name(material.image);
                if (images.count(material.image) == 0) find(material.image, images[material.image]);
            }
        } else return "only .glb, .gltf, .fbx, .obj and .zip files can be opened";
        if (problem.empty() && model.faces.empty()) problem = "the model has no faces";
        if (!problem.empty()) return problem;
        if (std::any_of(model.faces.begin(), model.faces.end(), [](const Face& face) { return !face.normals; })) {
            join_points(model);
            add_normals(model);
        }
        return {};
    }
}
