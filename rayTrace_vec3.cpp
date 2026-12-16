//CSCI 5607 Project 3A - Ray Tracing I
//Started from the HW3 code (rayTrace_vec3.cpp). Spheres, CSG with spheres, ambient, point,
//directional and spot lights, shadows, reflection, refraction with Fresnel, three kinds of
//supersampling, motion blur, depth of field, PNG or BMP output, and an optional live window.
//
//To Compile:  g++ -O2 -std=c++17 rayTrace_vec3.cpp -o raytracer -pthread
//With the live window (SDL3 + OpenGL), add:  -DUSE_SDL glad/glad.c and the SDL3 flags (see README)
//To Run:      ./raytracer scene.txt

//Images Lib includes:
#define STB_IMAGE_IMPLEMENTATION //only place once in one .cpp file
#define STB_IMAGE_WRITE_IMPLEMENTATION //only place once in one .cpp files
#include "image_lib.h" //Defines an image class and a color class

//#Vec3 Library
#include "vec3.h"

//High resolution timer
#include <chrono>
#include <cmath>
#include <algorithm>
#include <limits>
#include <atomic>
#include <random>
#include <thread>

//Scene file parser
#include "parse_vec3.h"

const float EPSILON = 0.0001f;
const float INF = std::numeric_limits<float>::infinity();


struct Ray {
    vec3 origin;
    vec3 direction;
    float time;  //when during the exposure this ray was sent, 0 to 1 (motion blur)

    Ray(vec3 o, vec3 d, float t = 0) : origin(o), direction(d), time(t) {}
};

struct HitInfo {
    bool hit;
    float t;
    vec3 point;
    vec3 normal;  //always points out of the object, even when the ray hits it from inside
    Material material;

    HitInfo() : hit(false), t(INF) {}
};

//Where a ray enters and leaves a sphere (t0 <= t1, either can be negative). False if it misses.
bool sphereInterval(const Ray& ray, vec3 center, float radius, float& t0, float& t1) {
    vec3 oc = ray.origin - center;
    float a = dot(ray.direction, ray.direction);
    float b = 2.0f * dot(ray.direction, oc);
    float c = dot(oc, oc) - radius * radius;
    float discriminant = b * b - 4 * a * c;
    if (discriminant < 0) return false;
    t0 = (-b - sqrt(discriminant))/(2.0f*a);
    t1 = (-b + sqrt(discriminant))/(2.0f*a);
    return true;
}

//A moving sphere is at center + time*velocity
vec3 centerAt(const Sphere& s, float time) {
    return s.center + time * s.velocity;
}

HitInfo raySphereIntersect(const Ray& ray, const Sphere& sphere) {
    HitInfo info;
    vec3 center = centerAt(sphere, ray.time);
    float t0, t1;
    if (!sphereInterval(ray, center, sphere.radius, t0, t1)) return info;

    float t = t0;
    if (t < EPSILON) {
        t = t1;
        if (t < EPSILON) {
            return info;
        }
    }

    info.hit = true;
    info.t = t;
    info.point = ray.origin + t * ray.direction;
    info.normal = (info.point - center).normalized();
    info.material = sphere.material;

    return info;
}

//CSG: list the places where the ray crosses the surface of the combined solid, in order,
//and return the first one in front of the ray. Surfaces that come from the subtracted sphere
//face into that sphere, so their normals are flipped.
HitInfo rayCSGIntersect(const Ray& ray, const CSG& csg) {
    HitInfo info;
    float a0, a1, b0, b1;
    if (!sphereInterval(ray, csg.a.center, csg.a.radius, a0, a1)) return info;  //both operations need a
    bool hitB = sphereInterval(ray, csg.b.center, csg.b.radius, b0, b1);

    struct Boundary { float t; const Sphere* s; bool flip; };
    Boundary list[4];
    int n = 0;
    if (csg.op == CSG_INTERSECTION) {
        if (!hitB) return info;
        float t0 = std::max(a0, b0), t1 = std::min(a1, b1);
        if (t0 >= t1) return info;
        list[n++] = {t0, a0 > b0 ? &csg.a : &csg.b, false};
        list[n++] = {t1, a1 < b1 ? &csg.a : &csg.b, false};
    }
    else {  //difference: a minus b
        if (!hitB || b1 <= a0 || b0 >= a1) {
            list[n++] = {a0, &csg.a, false};
            list[n++] = {a1, &csg.a, false};
        }
        else {
            if (a0 < b0) { list[n++] = {a0, &csg.a, false}; list[n++] = {b0, &csg.b, true}; }
            if (b1 < a1) { list[n++] = {b1, &csg.b, true}; list[n++] = {a1, &csg.a, false}; }
        }
    }
    for (int i = 0; i < n; i++) {
        if (list[i].t > EPSILON) {
            info.hit = true;
            info.t = list[i].t;
            info.point = ray.origin + info.t * ray.direction;
            vec3 normal = (info.point - list[i].s->center).normalized();
            info.normal = list[i].flip ? -1.0f * normal : normal;
            info.material = csg.material;
            return info;
        }
    }
    return info;
}

HitInfo intersectScene(const Ray& ray) {
    HitInfo closest;

    for (const auto& sphere : spheres) {
        HitInfo info = raySphereIntersect(ray, sphere);
        if (info.hit && info.t < closest.t) {
            closest = info;
        }
    }
    for (const auto& csg : csgs) {
        HitInfo info = rayCSGIntersect(ray, csg);
        if (info.hit && info.t < closest.t) {
            closest = info;
        }
    }

    return closest;
}

bool inShadow(const vec3& point, const vec3& lightDir, float lightDist, float time) {
    Ray shadowRay(point + EPSILON * lightDir, lightDir, time);
    HitInfo shadowHit = intersectScene(shadowRay);
    return shadowHit.hit && shadowHit.t < lightDist - EPSILON;
}

//Diffuse plus Phong specular from one light coming from direction lightDir
vec3 lightContribution(const HitInfo& hit, const vec3& normal, const vec3& viewDir, const vec3& lightDir, const vec3& lightColor) {
    float diff = std::max(0.0f, dot(normal, lightDir));
    vec3 diffuse = diff * mult(hit.material.diffuse, lightColor);
    vec3 reflectDir = 2.0f * dot(lightDir, normal) * normal - lightDir;
    float spec = pow(std::max(0.0f, dot(reflectDir, viewDir)), hit.material.shininess);
    if (diff <= 0) spec = 0;  //no highlight on the side facing away from the light
    vec3 specular = spec * mult(hit.material.specular, lightColor);
    return diffuse + specular;
}

// phong shading
vec3 computePhong(const HitInfo& hit, const vec3& normal, const vec3& viewDir, float time) {

    // ambient component
    vec3 color = mult(hit.material.ambient, ambientLight);

    for (const auto& light : pointLights) {
        vec3 lightDir = light.position - hit.point;
        float lightDist = lightDir.length();
        lightDir = lightDir.normalized();
        if (!inShadow(hit.point, lightDir, lightDist, time)) {
            float attenuation = 1.0f / (lightDist * lightDist);
            color = color + attenuation * lightContribution(hit, normal, viewDir, lightDir, light.color);
        }
    }

    // directional lights
    for (const auto& light : directionalLights) {
        vec3 lightDir = -1.0f * light.direction;
        if (!inShadow(hit.point, lightDir, INF, time)) {
            color = color + lightContribution(hit, normal, viewDir, lightDir, light.color);
        }
    }

    // spot lights: full strength inside angle1, fading to nothing at angle2
    for (const auto& light : spotLights) {
        vec3 lightDir = light.position - hit.point;
        float lightDist = lightDir.length();
        lightDir = lightDir.normalized();
        float cosTheta = std::max(-1.0f, std::min(1.0f, dot(-1.0f * lightDir, light.direction)));
        float theta = acos(cosTheta) * 180.0f / M_PI;
        if (theta > light.angle2) continue;
        float intensity = 1.0f;
        if (theta > light.angle1) {
            intensity = (light.angle2 - theta) / (light.angle2 - light.angle1);
        }
        if (!inShadow(hit.point, lightDir, lightDist, time)) {
            float attenuation = 1.0f / (lightDist * lightDist);
            color = color + (intensity * attenuation) * lightContribution(hit, normal, viewDir, lightDir, light.color);
        }
    }

    return color;
}

vec3 traceRay(const Ray& ray, int depth);

vec3 reflectDir(const vec3& d, const vec3& n) {
    return d - 2.0f * dot(d, n) * n;
}

vec3 shade(const HitInfo& hit, const Ray& ray, int depth) {
    if (depth <= 0) return vec3(0,0,0);

    //Normal facing the ray, for lighting and reflection (the ray can hit a glass sphere from inside)
    bool inside = dot(ray.direction, hit.normal) > 0;
    vec3 normal = inside ? -1.0f * hit.normal : hit.normal;
    vec3 viewDir = -1.0f * ray.direction;
    vec3 color = computePhong(hit, normal, viewDir, ray.time);

    // reflection, weighted by the specular color
    vec3 ks = hit.material.specular;
    if (ks.x + ks.y + ks.z > 0.01f) {
        Ray reflectRay(hit.point + EPSILON * normal, reflectDir(ray.direction, normal), ray.time);
        color = color + mult(ks, traceRay(reflectRay, depth - 1));
    }

    // refraction, weighted by the transmissive color. Snell's law bends the ray, and Schlick's
    // approximation of the Fresnel equations splits the light between the bent ray and a reflection.
    vec3 kt = hit.material.transmissive;
    if (kt.x + kt.y + kt.z > 0.01f) {
        float eta = inside ? hit.material.ior : 1.0f / hit.material.ior;  //n1 / n2
        float cosi = -dot(ray.direction, normal);
        float k = 1 - eta * eta * (1 - cosi * cosi);
        Ray mirrorRay(hit.point + EPSILON * normal, reflectDir(ray.direction, normal), ray.time);
        vec3 mirrored = traceRay(mirrorRay, depth - 1);
        if (k < 0) {  //total internal reflection
            color = color + mult(kt, mirrored);
        }
        else {
            vec3 refractDir = (eta * ray.direction + (eta * cosi - sqrt(k)) * normal).normalized();
            Ray refractRay(hit.point - EPSILON * normal, refractDir, ray.time);
            vec3 refracted = traceRay(refractRay, depth - 1);
            float r0 = (hit.material.ior - 1) / (hit.material.ior + 1);
            r0 = r0 * r0;
            float c = eta > 1 ? sqrt(k) : cosi;  //use the angle on the less dense side
            float fresnel = r0 + (1 - r0) * pow(1 - c, 5);
            color = color + mult(kt, fresnel * mirrored + (1 - fresnel) * refracted);
        }
    }

    return color;
}

// Trace a ray through the scene
vec3 traceRay(const Ray& ray, int depth) {
    HitInfo hit = intersectScene(ray);

    if (hit.hit) {
        return shade(hit, ray, depth);
    }

    return backgroundColor;
}

//------------------------------------------------------------------------------ camera and sampling
float imgW, imgH, halfW, halfH, d;

//A ray through film position (px, py), in pixels from the top left corner. With a lens,
//(lu, lv) picks the point on the lens (each between -1 and 1), and the ray is aimed at the
//point on the focus plane that the pinhole ray would have hit.
Ray cameraRay(float px, float py, float time, float lu, float lv) {
    float u = halfW - px;
    float v = halfH - py;
    vec3 p = eye - d*forward + u*right + v*up;
    vec3 rayDir = (p - eye).normalized();
    if (lensRadius <= 0) return Ray(eye, rayDir, time);
    vec3 viewAxis = -1.0f * forward;  //the course convention looks down -forward
    vec3 focusPoint = eye + (focusDistance / dot(rayDir, viewAxis)) * rayDir;
    vec3 lensPoint = eye + lensRadius * (lu * right + lv * up);
    return Ray(lensPoint, (focusPoint - lensPoint).normalized(), time);
}

struct Sampler {
    std::mt19937 rng;
    std::uniform_real_distribution<float> uni{0.0f, 1.0f};
    Sampler(unsigned seed) : rng(seed) {}
    float next() { return uni(rng); }
    //A uniform point on the unit disk (for the lens)
    void disk(float& x, float& y) {
        do { x = 2*next() - 1; y = 2*next() - 1; } while (x*x + y*y > 1);
    }
};

//One camera sample at (px, py). Every sample gets its own moment in the exposure and its own
//point on the lens, which is what blurs moving and out of focus objects.
vec3 sampleAt(float px, float py, Sampler& s) {
    float lu = 0, lv = 0;
    if (lensRadius > 0) s.disk(lu, lv);
    Ray ray = cameraRay(px, py, s.next(), lu, lv);
    vec3 c = traceRay(ray, maxDepth);
    return c.clampTo1();  //clamp each sample, so one bright highlight doesn't spread over the pixel
}

//The average of an n x n set of samples over pixel (i, j). Jittered puts each sample at a random
//spot in its own cell of the grid, uniform puts it at the center of the cell.
vec3 gridSamples(int i, int j, int n, bool jitter, Sampler& s) {
    vec3 sum(0,0,0);
    for (int a = 0; a < n; a++)
        for (int b = 0; b < n; b++) {
            float ox = jitter ? s.next() : 0.5f, oy = jitter ? s.next() : 0.5f;
            sum = sum + sampleAt(i + (a + ox)/n, j + (b + oy)/n, s);
        }
    return (1.0f/(n*n)) * sum;
}

std::atomic<long long> totalSamples(0);

vec3 renderPixel(int i, int j, Sampler& s) {
    int n = samplesPerSide;
    if (samplingMode == "jittered") {
        totalSamples += n*n;
        return gridSamples(i, j, n, true, s);
    }
    if (samplingMode == "adaptive" && n > 2) {
        //2 x 2 jittered first; only pixels where those four disagree get the full n x n
        vec3 first[4], sum(0,0,0);
        float lo[3] = {1,1,1}, hi[3] = {0,0,0};
        for (int k = 0; k < 4; k++) {
            first[k] = sampleAt(i + (k%2 + s.next())/2, j + (k/2 + s.next())/2, s);
            sum = sum + first[k];
            float c[3] = {first[k].x, first[k].y, first[k].z};
            for (int ch = 0; ch < 3; ch++) { lo[ch] = std::min(lo[ch], c[ch]); hi[ch] = std::max(hi[ch], c[ch]); }
        }
        float spread = std::max({hi[0]-lo[0], hi[1]-lo[1], hi[2]-lo[2]});
        if (spread <= adaptiveThreshold) {
            totalSamples += 4;
            return 0.25f * sum;
        }
        totalSamples += 4 + n*n;
        vec3 more = gridSamples(i, j, n, true, s);
        return (1.0f/(4 + n*n)) * (sum + (float)(n*n) * more);
    }
    totalSamples += n*n;
    return gridSamples(i, j, n, false, s);
}

//------------------------------------------------------------------------------ optional window
std::vector<unsigned char> pixels;
std::atomic<int> rowsDone(0);
std::atomic<bool> renderFinished(false);

#ifdef USE_SDL
#include "glad/glad.h"
#include <SDL3/SDL.h>

//Shows the image as the rows come in, using OpenGL to draw it as a texture on a full window quad
void showWindow(double& renderMs) {
    if (!SDL_Init(SDL_INIT_VIDEO)) { printf("SDL_Init Error: %s\n", SDL_GetError()); return; }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2);
    float scale = std::min(1.0f, 1000.0f / std::max(img_width, img_height));
    SDL_Window* window = SDL_CreateWindow("Ray tracing", (int)(img_width*scale), (int)(img_height*scale), SDL_WINDOW_OPENGL);
    SDL_GLContext context = window ? SDL_GL_CreateContext(window) : NULL;
    if (!context || !gladLoadGLLoader((GLADloadproc)SDL_GL_GetProcAddress)) {
        printf("Could not open an OpenGL window: %s\n", SDL_GetError());
        return;
    }
    const char* vs = "#version 150 core\n in vec2 pos; out vec2 uv;"
                     "void main(){ uv = vec2(pos.x*0.5+0.5, 0.5-pos.y*0.5); gl_Position = vec4(pos,0,1); }";
    const char* fs = "#version 150 core\n in vec2 uv; uniform sampler2D img; out vec4 outColor;"
                     "void main(){ outColor = texture(img, uv); }";
    GLuint vert = glCreateShader(GL_VERTEX_SHADER); glShaderSource(vert, 1, &vs, NULL); glCompileShader(vert);
    GLuint frag = glCreateShader(GL_FRAGMENT_SHADER); glShaderSource(frag, 1, &fs, NULL); glCompileShader(frag);
    GLuint prog = glCreateProgram(); glAttachShader(prog, vert); glAttachShader(prog, frag);
    glBindAttribLocation(prog, 0, "pos"); glBindFragDataLocation(prog, 0, "outColor");
    glLinkProgram(prog); glUseProgram(prog);
    float quad[] = {-1,-1, 1,-1, -1,1, 1,1};
    GLuint vao, vbo;
    glGenVertexArrays(1, &vao); glBindVertexArray(vao);
    glGenBuffers(1, &vbo); glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0); glEnableVertexAttribArray(0);
    GLuint tex; glGenTextures(1, &tex); glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, img_width, img_height, 0, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());

    bool done = false, titled = false;
    while (!done) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) done = true;
            if (e.type == SDL_EVENT_KEY_DOWN && (e.key.key == SDLK_ESCAPE || e.key.key == SDLK_Q)) done = true;
        }
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, img_width, img_height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
        glClear(GL_COLOR_BUFFER_BIT);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        SDL_GL_SwapWindow(window);
        char title[128];
        if (!renderFinished) {
            snprintf(title, sizeof(title), "Ray tracing %s: %d%%", imgName.c_str(), 100*rowsDone/img_height);
            SDL_SetWindowTitle(window, title);
        }
        else if (!titled) {
            snprintf(title, sizeof(title), "%s, done in %.2f s (Esc to close)", imgName.c_str(), renderMs/1000);
            SDL_SetWindowTitle(window, title);
            titled = true;
        }
        SDL_Delay(30);
    }
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
}
#endif

int main(int argc, char** argv){

  //Read command line paramaters to get scene file
  if (argc < 2){
     std::cout << "Usage: ./raytracer scenefile [--threads n]\n";
     return(0);
  }
  std::string secenFileName = argv[1];
  int numThreads = std::max(1u, std::thread::hardware_concurrency());
  for (int a = 2; a + 1 < argc; a++)
    if (std::string(argv[a]) == "--threads") numThreads = std::max(1, atoi(argv[a+1]));

  //Parse Scene File
  parseSceneFile(secenFileName);

  imgW = img_width; imgH = img_height;
  halfW = imgW/2; halfH = imgH/2;
  d = halfH / tanf(halfAngleVFOV * (M_PI / 180.0f));
  pixels.assign(img_width * img_height * 3, 0);

  //Rows are handed out to the threads one at a time
  std::atomic<int> nextRow(0);
  auto t_start = std::chrono::high_resolution_clock::now();
  double renderMs = 0;
  auto worker = [&](int id) {
    Sampler s(12345u + 7919u*id);
    for (int j = nextRow++; j < img_height; j = nextRow++) {
      for (int i = 0; i < img_width; i++) {
        vec3 color = renderPixel(i, j, s).clampTo1();
        int idx = (j* img_width + i)*3;
        pixels[idx + 0] = (unsigned char)(color.x * 255 + 0.5f); // r
        pixels[idx + 1] = (unsigned char)(color.y * 255 + 0.5f); // g
        pixels[idx + 2] = (unsigned char)(color.z * 255 + 0.5f); // b
      }
      int done = ++rowsDone;
      if (done % std::max(1, img_height/10) == 0) printf("  %d%%\n", 100*done/img_height);
    }
  };
  std::thread renderer([&]{
    std::vector<std::thread> pool;
    for (int t = 0; t < numThreads; t++) pool.emplace_back(worker, t);
    for (auto& t : pool) t.join();
    renderMs = std::chrono::duration<double, std::milli>(std::chrono::high_resolution_clock::now()-t_start).count();
    renderFinished = true;
  });

#ifdef USE_SDL
  showWindow(renderMs);
#endif
  renderer.join();

  printf("Rendering took %.2f ms (%d threads, %s sampling, %.2f samples per pixel)\n", renderMs, numThreads,
         samplingMode.c_str(), totalSamples/(double)(img_width*img_height));
  std::cout << "Writing image to " << imgName << std::endl;
  std::string ext = imgName.size() > 4 ? imgName.substr(imgName.size()-4) : "";
  if (ext == ".bmp" || ext == ".BMP")
    stbi_write_bmp(imgName.c_str(), img_width, img_height, 3, pixels.data());
  else
    stbi_write_png(imgName.c_str(), img_width, img_height, 3, pixels.data(), img_width * 3);
  return 0;
}
