#include "desktop_frost.h"
#include "render/backend/render_backend.h"
#include "render/core/shader_program.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>

namespace ballpaper {
namespace {
class FrostProgram final : public RenderExtension {
public:
  ShaderProgram shader,present;
  GLuint texture=0;
  std::unique_ptr<RenderFramebuffer> horizontal,finished;
  std::shared_ptr<const DesktopSnapshot> source;
  bool attempted=false,ready=false;
  void destroy() override {
    shader.destroy();present.destroy();horizontal.reset();finished.reset();
    if(texture)glDeleteTextures(1,&texture);
    texture=0;source.reset();attempted=ready=false;
  }
  void abandon() noexcept override {
    shader.abandon();present.abandon();
    if(horizontal)horizontal->abandon();
    if(finished)finished->abandon();
    horizontal.reset();finished.reset();texture=0;source.reset();attempted=ready=false;
  }
  bool prepare(RenderBackend& backend,const std::shared_ptr<const DesktopSnapshot>& image) {
    if(source==image && attempted)return ready;
    destroy();source=image;attempted=true;
    const auto started=std::chrono::steady_clock::now();
    GLint target,viewport[4],scissor[4],unpack;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING,&target);glGetIntegerv(GL_VIEWPORT,viewport);
    glGetIntegerv(GL_SCISSOR_BOX,scissor);glGetIntegerv(GL_UNPACK_ALIGNMENT,&unpack);
    const bool clipped=glIsEnabled(GL_SCISSOR_TEST);
    struct Restore {
      RenderBackend& backend;GLint target,*viewport,*scissor,unpack;bool clipped;
      ~Restore(){glBindFramebuffer(GL_FRAMEBUFFER,target);glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);
        glScissor(scissor[0],scissor[1],scissor[2],scissor[3]);if(clipped)glEnable(GL_SCISSOR_TEST);else glDisable(GL_SCISSOR_TEST);
        glPixelStorei(GL_UNPACK_ALIGNMENT,unpack);backend.setBlendMode(RenderBlendMode::PremultipliedAlpha);}
    } restore{backend,target,viewport,scissor,unpack,clipped};
    try {
      // A fullscreen backdrop needs hard edges. The general image renderer
      // antialiases its boundary, which would leak live desktop pixels there.
      present.create(R"(
precision highp float;
attribute vec2 point;
uniform vec2 surface_size,size;
uniform mat3 transform;
varying vec2 uv;
void main(){
  uv=point;
  vec2 p=(transform*vec3(point*size,1)).xy/surface_size;
  gl_Position=vec4(p.x*2.0-1.0,1.0-p.y*2.0,0,1);
}
)",R"(
precision highp float;
uniform sampler2D image;
uniform float opacity;
varying vec2 uv;
void main(){gl_FragColor=vec4(texture2D(image,uv).rgb,1)*opacity;}
)");
      shader.create(R"(
precision highp float;
attribute vec2 point;
varying vec2 uv;
void main(){uv=point;gl_Position=vec4(point*2.0-1.0,0,1);}
)",R"(
precision highp float;
uniform sampler2D image;
uniform vec2 step_uv;
uniform mat3 source_transform;
uniform bool bgra;
uniform float gain;
varying vec2 uv;
void main(){
  vec2 origin=(source_transform*vec3(uv,1)).xy;
  vec2 step=(source_transform*vec3(step_uv,0)).xy;
  vec3 c=vec3(0);float total=0.0;
  for(int i=-6;i<=6;++i){
    float d=float(i),weight=exp(-d*d/8.0);
    c+=texture2D(image,origin+step*d).rgb*weight;total+=weight;
  }
  c*=gain/total;
  if(bgra)c=c.bgr;
  gl_FragColor=vec4(c,1);
}
)");
      if(!shader.isValid() || !present.isValid())return false;
      GLint limit;glGetIntegerv(GL_MAX_TEXTURE_SIZE,&limit);
      if(image->width>limit || image->height>limit)return false;
      const bool rotated=image->transform%2;
      const int width=std::max(1,(rotated?image->height:image->width)/4);
      const int height=std::max(1,(rotated?image->width:image->height)/4);
      horizontal=backend.createFramebuffer(width,height);finished=backend.createFramebuffer(width,height);
      if(!horizontal || !finished || !horizontal->valid() || !finished->valid())return false;
      glActiveTexture(GL_TEXTURE0);glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D,texture);
      glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
      glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
      glPixelStorei(GL_UNPACK_ALIGNMENT,1);
      glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,image->width,image->height,0,GL_RGBA,GL_UNSIGNED_BYTE,image->pixels.data());
      glDisable(GL_SCISSOR_TEST);backend.setBlendMode(RenderBlendMode::Disabled);
      const auto id=shader.id();glUseProgram(id);
      auto loc=[id](const char* key){return glGetUniformLocation(id,key);};
      glUniform1i(loc("image"),0);
      // Inverse output transform: displayed UV -> captured buffer UV.
      static constexpr std::array<std::array<GLfloat,9>,8> transforms{{
        {1,0,0, 0,1,0, 0,0,1}, {0,-1,0, 1,0,0, 0,1,1},
        {-1,0,0, 0,-1,0, 1,1,1}, {0,1,0, -1,0,0, 1,0,1},
        {-1,0,0, 0,1,0, 1,0,1}, {0,1,0, 1,0,0, 0,0,1},
        {1,0,0, 0,-1,0, 0,1,1}, {0,-1,0, -1,0,0, 1,1,1}
      }};
      auto mapping=transforms.at(image->transform);
      if(image->yInvert){mapping[1]=-mapping[1];mapping[4]=-mapping[4];mapping[7]=1-mapping[7];}
      glUniformMatrix3fv(loc("source_transform"),1,GL_FALSE,mapping.data());
      glUniform1i(loc("bgra"),image->bgra);glUniform1f(loc("gain"),1);
      const GLfloat points[]{0,0,1,0,0,1,0,1,1,0,1,1};
      const GLuint attr=glGetAttribLocation(id,"point");
      glBindBuffer(GL_ARRAY_BUFFER,0);glVertexAttribPointer(attr,2,GL_FLOAT,GL_FALSE,0,points);glEnableVertexAttribArray(attr);
      backend.bindFramebuffer(*horizontal);glViewport(0,0,width,height);
      glUniform2f(loc("step_uv"),1.F/width,0);
      glDrawArrays(GL_TRIANGLES,0,6);
      backend.bindFramebuffer(*finished);glBindTexture(GL_TEXTURE_2D,horizontal->colorTexture().value());
      glUniformMatrix3fv(loc("source_transform"),1,GL_FALSE,transforms[0].data());
      glUniform1i(loc("bgra"),0);glUniform1f(loc("gain"),.62F);
      glUniform2f(loc("step_uv"),0,1.F/height);
      glDrawArrays(GL_TRIANGLES,0,6);glDisableVertexAttribArray(attr);
      ready=glGetError()==GL_NO_ERROR;
      glDeleteTextures(1,&texture);texture=0;horizontal.reset();
      const auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
      std::clog<<"ballpaper: Desktop frost prepared "<<width<<'x'<<height<<" in "<<ms<<" ms (CPU submission)\n";
    }catch(const std::exception& e){std::cerr<<"ballpaper: Desktop frost: "<<e.what()<<'\n';}
    return ready;
  }
};
}
void DesktopFrostNode::draw(RenderBackend& backend,const CustomDrawContext& c) const {
  if(!snapshot || c.width<=0 || c.height<=0)return;
  auto& program=backend.extension<FrostProgram>();
  if(!program.prepare(backend,snapshot))return;
  backend.setBlendMode(RenderBlendMode::PremultipliedAlpha);
  const auto id=program.present.id();glUseProgram(id);
  auto loc=[id](const char* name){return glGetUniformLocation(id,name);};
  glUniform2f(loc("surface_size"),c.surfaceWidth,c.surfaceHeight);glUniform2f(loc("size"),c.width,c.height);
  glUniformMatrix3fv(loc("transform"),1,GL_FALSE,c.transform.m.data());
  glUniform1f(loc("opacity"),c.opacity);glUniform1i(loc("image"),0);
  glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,program.finished->colorTexture().value());
  const GLfloat points[]{0,0,1,0,0,1,0,1,1,0,1,1};
  const GLuint attr=glGetAttribLocation(id,"point");glBindBuffer(GL_ARRAY_BUFFER,0);
  glVertexAttribPointer(attr,2,GL_FLOAT,GL_FALSE,0,points);glEnableVertexAttribArray(attr);
  glDrawArrays(GL_TRIANGLES,0,6);glDisableVertexAttribArray(attr);
}
}
