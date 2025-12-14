#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <vector>
#include <iostream>
#include <cmath>
#include <cstdlib>

constexpr float PI = 3.14159265359f;
const unsigned int SCR_WIDTH = 1200;
const unsigned int SCR_HEIGHT = 800;

glm::vec3 cameraPos = glm::vec3(0.0f, 3.0f, 10.0f);
glm::vec3 cameraFront = glm::vec3(0.0f, -0.2f, -1.0f);
glm::vec3 cameraUp = glm::vec3(0.0f, 1.0f, 0.0f);

float deltaTime = 0.0f;
float lastFrame = 0.0f;

float earthAngle = 0.0f;
float moonAngle = 0.0f;
const float EARTH_ORBIT_RADIUS = 4.0f;
const float EARTH_RADIUS = 0.45f;
const float MOON_ORBIT_RADIUS = 2.0f;
const float MOON_RADIUS = 0.6f;

const float EARTH_SPEED = 0.4f;
const float MOON_SPEED = 1.8f;
enum class EclipseMode { None, Solar, Lunar };
EclipseMode g_mode = EclipseMode::None;
const char* vertexShaderSource = R"(
#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;

out vec3 FragPos;
out vec3 Normal;

uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;

void main()
{
    FragPos = vec3(model * vec4(aPos, 1.0));
    Normal  = mat3(transpose(inverse(model))) * aNormal;
    gl_Position = projection * view * vec4(FragPos, 1.0);
}
)";
const char* fragmentShaderSource = R"(
#version 330 core
out vec4 FragColor;

in vec3 FragPos;
in vec3 Normal;

uniform vec3 lightPos;
uniform vec3 viewPos;
uniform vec3 lightColor;
uniform vec3 objectColor;
uniform bool emissive;
uniform bool isMoon;

// NEW
uniform float lightIntensity;
uniform float moonDarken;
uniform vec3  moonTint;

float rand(vec3 p)
{
    return fract(sin(dot(p, vec3(12.9898,78.233,45.164))) * 43758.5453);
}

void main()
{
    // ===== Sun (emissive): 3D + glow
    if (emissive)
    {
        vec3 norm = normalize(Normal);
        vec3 viewDir = normalize(viewPos - FragPos);

        // إضاءة وهمية ثابتة حتى يظهر كأنه كرة 3D واضحة
        vec3 fakeLightDir = normalize(vec3(0.6, 0.8, 0.4));
        float diff = max(dot(norm, fakeLightDir), 0.0);

        // Rim glow (توهج على الأطراف)
        float rim = pow(1.0 - max(dot(norm, viewDir), 0.0), 2.2);

        // Flicker بسيط جداً (بدون time uniform: نعتمد على FragPos)
        float flicker = 0.08 * (rand(norm * 12.0) - 0.5);

        float glow = (1.10 + 0.70 * diff + 1.10 * rim + flicker);
        vec3 color = objectColor * glow;

        FragColor = vec4(color, 1.0);
        return;
    }

    vec3 norm = normalize(Normal);

    if (isMoon)
    {
        float noise = rand(FragPos * 6.0);
        norm *= (0.6 + noise * 0.4);
    }

    vec3 ambient = 0.25 * lightColor * lightIntensity;

    vec3 lightDir = normalize(lightPos - FragPos);
    float diff = max(dot(norm, lightDir), 0.0);
    vec3 diffuse = diff * lightColor * lightIntensity;

    vec3 viewDir = normalize(viewPos - FragPos);
    vec3 reflectDir = reflect(-lightDir, norm);
    float spec = pow(max(dot(viewDir, reflectDir), 0.0), 16);
    vec3 specular = 0.3 * spec * lightColor * lightIntensity;

    vec3 result = (ambient + diffuse + specular) * objectColor;

    // خسوف: نغمّق القمر ونضيف صبغة حمراء خفيفة
    if (isMoon)
    {
        result *= moonTint;
        result *= moonDarken;
    }

    FragColor = vec4(result, 1.0);
}
)";
const char* simpleVertexShader = R"(
#version 330 core
layout (location = 0) in vec3 aPos;

uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;
uniform float pointSize;
void main()
{
    gl_Position = projection * view * model * vec4(aPos, 1.0);
    gl_PointSize = pointSize;
}
)";

const char* simpleFragmentShader = R"(
#version 330 core
out vec4 FragColor;
uniform vec4 color;
void main()
{
    FragColor = color;
}
)";
static GLuint compileProgram(const char* vs, const char* fs)
{
    auto check = [](GLuint obj, bool program)
        {
            int success = 0;
            if (program) glGetProgramiv(obj, GL_LINK_STATUS, &success);
            else glGetShaderiv(obj, GL_COMPILE_STATUS, &success);

            if (!success)
            {
                char info[1024];
                if (program) glGetProgramInfoLog(obj, 1024, nullptr, info);
                else glGetShaderInfoLog(obj, 1024, nullptr, info);
                std::cerr << (program ? "PROGRAM LINK ERROR:\n" : "SHADER COMPILE ERROR:\n") << info << "\n";
            }
        };

    GLuint v = glCreateShader(GL_VERTEX_SHADER);
    glShaderSource(v, 1, &vs, nullptr);
    glCompileShader(v);
    check(v, false);

    GLuint f = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(f, 1, &fs, nullptr);
    glCompileShader(f);
    check(f, false);

    GLuint program = glCreateProgram();
    glAttachShader(program, v);
    glAttachShader(program, f);
    glLinkProgram(program);
    check(program, true);

    glDeleteShader(v);
    glDeleteShader(f);
    return program;
}

GLuint compileShader()
{
    return compileProgram(vertexShaderSource, fragmentShaderSource);
}
void generateSphere(std::vector<float>& vertices,
    std::vector<unsigned int>& indices,
    int sectors, int stacks)
{
    float x, y, z, xy;
    float sectorStep = 2 * PI / sectors;
    float stackStep = PI / stacks;

    for (int i = 0; i <= stacks; i++)
    {
        float stackAngle = PI / 2 - i * stackStep;
        xy = cos(stackAngle);
        z = sin(stackAngle);

        for (int j = 0; j <= sectors; j++)
        {
            float sectorAngle = j * sectorStep;
            x = xy * cos(sectorAngle);
            y = xy * sin(sectorAngle);

            vertices.insert(vertices.end(), { x, y, z, x, y, z });
        }
    }

    for (int i = 0; i < stacks; i++)
    {
        int k1 = i * (sectors + 1);
        int k2 = k1 + sectors + 1;
        for (int j = 0; j < sectors; j++, k1++, k2++)
        {
            if (i != 0)
            {
                indices.push_back(k1);
                indices.push_back(k2);
                indices.push_back(k1 + 1);
            }
            if (i != stacks - 1)
            {
                indices.push_back(k1 + 1);
                indices.push_back(k2);
                indices.push_back(k2 + 1);
            }
        }
    }
}
static float frand(float a, float b)
{
    return a + (b - a) * (float(rand()) / float(RAND_MAX));
}
void key_callback(GLFWwindow* window, int key, int scancode, int action, int mods)
{
    if (action != GLFW_PRESS) return;

    if (key == GLFW_KEY_ESCAPE)
        glfwSetWindowShouldClose(window, true);

    if (key == GLFW_KEY_G)
    {
        g_mode = (g_mode == EclipseMode::Solar) ? EclipseMode::None : EclipseMode::Solar;
    }
    else if (key == GLFW_KEY_H)
    {
        g_mode = (g_mode == EclipseMode::Lunar) ? EclipseMode::None : EclipseMode::Lunar;
    }
}
int main()
{
    glfwInit();
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    GLFWwindow* window = glfwCreateWindow(SCR_WIDTH, SCR_HEIGHT, "Realistic Earth - Moon System", nullptr, nullptr);
    glfwMakeContextCurrent(window);
    gladLoadGLLoader((GLADloadproc)glfwGetProcAddress);
    glfwSetKeyCallback(window, key_callback);

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_PROGRAM_POINT_SIZE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    GLuint shader = compileShader();
    GLuint simpleShader = compileProgram(simpleVertexShader, simpleFragmentShader);

    std::vector<float> vertices;
    std::vector<unsigned int> indices;
    generateSphere(vertices, indices, 48, 48);

    GLuint VAO, VBO, EBO;
    glGenVertexArrays(1, &VAO);
    glGenBuffers(1, &VBO);
    glGenBuffers(1, &EBO);

    glBindVertexArray(VAO);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);
    glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(float), vertices.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, EBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(unsigned int), indices.data(), GL_STATIC_DRAW);

    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);

    glBindVertexArray(0);
    std::vector<float> circle;
    const int CIRCLE_SEG = 360;
    circle.reserve(CIRCLE_SEG * 3);
    for (int i = 0; i < CIRCLE_SEG; i++)
    {
        float a = glm::radians((float)i);
        circle.push_back(std::cos(a));
        circle.push_back(0.0f);
        circle.push_back(std::sin(a));
    }

    GLuint orbitVAO, orbitVBO;
    glGenVertexArrays(1, &orbitVAO);
    glGenBuffers(1, &orbitVBO);

    glBindVertexArray(orbitVAO);
    glBindBuffer(GL_ARRAY_BUFFER, orbitVBO);
    glBufferData(GL_ARRAY_BUFFER, circle.size() * sizeof(float), circle.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glBindVertexArray(0);
    srand(7);
    std::vector<float> stars;
    const int STAR_COUNT = 1500;
    stars.reserve(STAR_COUNT * 3);

    for (int i = 0; i < STAR_COUNT; i++)
    {
        float r = frand(18.0f, 45.0f);
        float theta = frand(0.0f, 2.0f * PI);
        float phi = frand(0.0f, PI);

        float x = r * std::sin(phi) * std::cos(theta);
        float y = r * std::cos(phi) * 0.5f;
        float z = r * std::sin(phi) * std::sin(theta);

        stars.push_back(x);
        stars.push_back(y);
        stars.push_back(z);
    }

    GLuint starsVAO, starsVBO;
    glGenVertexArrays(1, &starsVAO);
    glGenBuffers(1, &starsVBO);

    glBindVertexArray(starsVAO);
    glBindBuffer(GL_ARRAY_BUFFER, starsVBO);
    glBufferData(GL_ARRAY_BUFFER, stars.size() * sizeof(float), stars.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glBindVertexArray(0);

    while (!glfwWindowShouldClose(window))
    {
        float time = glfwGetTime();
        deltaTime = time - lastFrame;
        lastFrame = time;

        earthAngle += deltaTime * EARTH_SPEED;
        moonAngle += deltaTime * MOON_SPEED;

        glClearColor(0.02f, 0.02f, 0.06f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        glm::mat4 projection = glm::perspective(glm::radians(45.0f),
            (float)SCR_WIDTH / SCR_HEIGHT, 0.1f, 100.0f);
        glm::mat4 view = glm::lookAt(cameraPos, cameraPos + cameraFront, cameraUp);

        glm::vec3 earthPos(
            cos(earthAngle) * EARTH_ORBIT_RADIUS,
            0.0f,
            sin(earthAngle) * EARTH_ORBIT_RADIUS
        );
        glUseProgram(simpleShader);
        glUniformMatrix4fv(glGetUniformLocation(simpleShader, "view"), 1, GL_FALSE, glm::value_ptr(view));
        glUniformMatrix4fv(glGetUniformLocation(simpleShader, "projection"), 1, GL_FALSE, glm::value_ptr(projection));
        glUniformMatrix4fv(glGetUniformLocation(simpleShader, "model"), 1, GL_FALSE, glm::value_ptr(glm::mat4(1.0f)));
        glUniform1f(glGetUniformLocation(simpleShader, "pointSize"), 2.0f);
        glUniform4f(glGetUniformLocation(simpleShader, "color"), 1.0f, 1.0f, 1.0f, 0.9f);

        glDepthMask(GL_FALSE);
        glBindVertexArray(starsVAO);
        glDrawArrays(GL_POINTS, 0, STAR_COUNT);
        glBindVertexArray(0);
        glDepthMask(GL_TRUE);
        glUniform1f(glGetUniformLocation(simpleShader, "pointSize"), 1.0f);
        glUniform4f(glGetUniformLocation(simpleShader, "color"), 0.65f, 0.65f, 0.65f, 0.5f);
        glm::mat4 earthOrbit = glm::scale(glm::mat4(1.0f), glm::vec3(EARTH_ORBIT_RADIUS));
        glUniformMatrix4fv(glGetUniformLocation(simpleShader, "model"), 1, GL_FALSE, glm::value_ptr(earthOrbit));

        glBindVertexArray(orbitVAO);
        glLineWidth(1.5f);
        glDrawArrays(GL_LINE_LOOP, 0, CIRCLE_SEG);
        glBindVertexArray(0);
        glm::mat4 moonOrbit = glm::translate(glm::mat4(1.0f), earthPos);
        moonOrbit = glm::scale(moonOrbit, glm::vec3(MOON_ORBIT_RADIUS));
        glUniform4f(glGetUniformLocation(simpleShader, "color"), 0.7f, 0.7f, 0.7f, 0.35f);
        glUniformMatrix4fv(glGetUniformLocation(simpleShader, "model"), 1, GL_FALSE, glm::value_ptr(moonOrbit));

        glBindVertexArray(orbitVAO);
        glLineWidth(1.2f);
        glDrawArrays(GL_LINE_LOOP, 0, CIRCLE_SEG);
        glBindVertexArray(0);
        glUseProgram(shader);
        glUniformMatrix4fv(glGetUniformLocation(shader, "view"), 1, GL_FALSE, glm::value_ptr(view));
        glUniformMatrix4fv(glGetUniformLocation(shader, "projection"), 1, GL_FALSE, glm::value_ptr(projection));
        glUniform3fv(glGetUniformLocation(shader, "viewPos"), 1, glm::value_ptr(cameraPos));
        glUniform3f(glGetUniformLocation(shader, "lightPos"), 0, 0, 0);
        glUniform3f(glGetUniformLocation(shader, "lightColor"), 1, 0.95f, 0.8f);

        float lightIntensity = 1.0f;
        float moonDarken = 1.0f;
        glm::vec3 moonTint(1.0f);

        if (g_mode == EclipseMode::Solar)
        {
            lightIntensity = 0.85f;
        }
        else if (g_mode == EclipseMode::Lunar)
        {
            moonDarken = 0.28f;
            moonTint = glm::vec3(1.0f, 0.55f, 0.55f);
        }

        glUniform1f(glGetUniformLocation(shader, "lightIntensity"), lightIntensity);
        glUniform1f(glGetUniformLocation(shader, "moonDarken"), moonDarken);
        glUniform3f(glGetUniformLocation(shader, "moonTint"), moonTint.x, moonTint.y, moonTint.z);

        glBindVertexArray(VAO);
        glm::mat4 sun = glm::scale(glm::mat4(1.0f), glm::vec3(1.2f));
        glUniformMatrix4fv(glGetUniformLocation(shader, "model"), 1, GL_FALSE, glm::value_ptr(sun));
        glUniform3f(glGetUniformLocation(shader, "objectColor"), 1, 0.9f, 0.2f);
        glUniform1i(glGetUniformLocation(shader, "emissive"), 1);
        glUniform1i(glGetUniformLocation(shader, "isMoon"), 0);
        glDrawElements(GL_TRIANGLES, (GLsizei)indices.size(), GL_UNSIGNED_INT, 0);
        glm::mat4 earth = glm::translate(glm::mat4(1.0f), earthPos);
        earth = glm::scale(earth, glm::vec3(EARTH_RADIUS));

        glUniformMatrix4fv(glGetUniformLocation(shader, "model"), 1, GL_FALSE, glm::value_ptr(earth));
        glUniform3f(glGetUniformLocation(shader, "objectColor"), 0.2f, 0.4f, 1.0f);
        glUniform1i(glGetUniformLocation(shader, "emissive"), 0);
        glUniform1i(glGetUniformLocation(shader, "isMoon"), 0);
        glDrawElements(GL_TRIANGLES, (GLsizei)indices.size(), GL_UNSIGNED_INT, 0);
        glm::vec3 moonOffset;

        if (g_mode == EclipseMode::Solar)
        {
            glm::vec3 dirToSun = glm::normalize(-earthPos);
            moonOffset = dirToSun * MOON_ORBIT_RADIUS;
        }
        else if (g_mode == EclipseMode::Lunar)
        {
            glm::vec3 dirAwayFromSun = glm::normalize(earthPos);
            moonOffset = dirAwayFromSun * MOON_ORBIT_RADIUS;
        }
        else
        {
            moonOffset = glm::vec3(
                cos(moonAngle) * MOON_ORBIT_RADIUS,
                0.0f,
                sin(moonAngle) * MOON_ORBIT_RADIUS
            );
        }

        glm::mat4 moon = glm::translate(earth, moonOffset);
        moon = glm::scale(moon, glm::vec3(MOON_RADIUS));

        glUniformMatrix4fv(glGetUniformLocation(shader, "model"), 1, GL_FALSE, glm::value_ptr(moon));
        glUniform3f(glGetUniformLocation(shader, "objectColor"), 0.65f, 0.65f, 0.65f);
        glUniform1i(glGetUniformLocation(shader, "emissive"), 0);
        glUniform1i(glGetUniformLocation(shader, "isMoon"), 1);
        glDrawElements(GL_TRIANGLES, (GLsizei)indices.size(), GL_UNSIGNED_INT, 0);

        glBindVertexArray(0);

        glfwSwapBuffers(window);
        glfwPollEvents();
    }

    glfwTerminate();
    return 0;
}

