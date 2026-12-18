#include "particle_swarm.h"
#include "studio_shaders.h"
#include "transition_shaders.h"
#include "render/backend/render_backend.h"
#include "render/core/shader_program.h"
#include <algorithm>
#include <array>
#include <numeric>
#include <optional>
#include <cmath>

namespace ballpaper {
namespace {
constexpr int sampleSide = 64, sampleCount = sampleSide * sampleSide;
constexpr int seedParticleCount = 65536, particleGenerations = 8, particleCount = seedParticleCount * particleGenerations;
using Colour = std::array<float,3>;
using Point = std::array<float,2>;
float distanceSquared(const Colour& a,const Colour& b) {
  float sum=0;for(int c=0;c<3;++c)sum+=(a[c]-b[c])*(a[c]-b[c]);return sum;
}
struct Palette {
  std::array<Colour,4> colours{};
  std::array<Point,4> centres{};
  std::array<std::vector<int>,4> members;
  std::array<int,sampleCount> labels{};
  int count=1;
};
Palette clusterColours(const unsigned char* pixels) {
  std::array<Colour,sampleCount> samples;
  for(int i=0;i<sampleCount;++i)for(int c=0;c<3;++c)samples[i][c]=pixels[i*4+c]/255.F;
  Palette result;result.colours[0]=samples[0];
  // Farthest-colour seeding, followed by deterministic k-means. Colour groups
  // are sorted by population so primary/secondary colours map between images.
  while(result.count<4) {
    float farthest=0;int candidate=0;
    for(int i=0;i<sampleCount;++i) {
      float nearest=4;for(int k=0;k<result.count;++k)nearest=std::min(nearest,distanceSquared(samples[i],result.colours[k]));
      if(nearest>farthest){farthest=nearest;candidate=i;}
    }
    if(farthest<0.015F)break;
    result.colours[result.count++]=samples[candidate];
  }
  std::array<int,4> counts{};
  for(int iteration=0;iteration<8;++iteration) {
    std::array<Colour,4> sums{};counts.fill(0);
    for(int i=0;i<sampleCount;++i) {
      int chosen=0;float nearest=4;
      for(int k=0;k<result.count;++k) {
        const float distance=distanceSquared(samples[i],result.colours[k]);
        if(distance<nearest){nearest=distance;chosen=k;}
      }
      result.labels[i]=chosen;++counts[chosen];
      for(int c=0;c<3;++c)sums[chosen][c]+=samples[i][c];
    }
    for(int k=0;k<result.count;++k)if(counts[k])for(int c=0;c<3;++c)result.colours[k][c]=sums[k][c]/counts[k];
  }
  std::array<int,4> order{0,1,2,3},rank{};
  std::stable_sort(order.begin(),order.begin()+result.count,[&](int a,int b){return counts[a]>counts[b];});
  auto colours=result.colours;
  for(int k=0;k<result.count;++k){rank[order[k]]=k;result.colours[k]=colours[order[k]];}
  for(int i=0;i<sampleCount;++i) {
    const int k=result.labels[i]=rank[result.labels[i]];
    result.members[k].push_back(i);
    result.centres[k][0]+=(i%sampleSide+.5F)/sampleSide;
    result.centres[k][1]+=(i/sampleSide+.5F)/sampleSide;
  }
  while(result.count>1 && result.members[result.count-1].empty())--result.count;
  for(int k=0;k<result.count;++k)for(float& coordinate:result.centres[k])coordinate/=result.members[k].size();
  return result;
}
Palette highlightRegions(const unsigned char* pixels) {
  const auto palette=clusterColours(pixels);
  Colour average{};
  for(int k=0;k<palette.count;++k)for(int c=0;c<3;++c)
    average[c]+=palette.colours[k][c]*palette.members[k].size()/sampleCount;
  auto luminance=[](const Colour& c){return .2126F*c[0]+.7152F*c[1]+.0722F*c[2];};
  struct Candidate {int x,y,colour;float score;};
  std::vector<Candidate> candidates;
  constexpr int radius=8;
  for(int k=0;k<palette.count;++k) {
    const auto& colour=palette.colours[k];
    const float area=float(palette.members[k].size())/sampleCount;
    const float chroma=*std::max_element(colour.begin(),colour.end())-*std::min_element(colour.begin(),colour.end());
    // Prefer a concentrated bright/contrasting accent to the large background
    // colour. A flat image still gets one local, central emission point.
    const float accent=(.1F+1.5F*std::max(0.F,luminance(colour)-luminance(average))+
      .7F*std::sqrt(distanceSquared(colour,average))+.2F*chroma)*(1-.85F*std::sqrt(area));
    for(int y=2;y<sampleSide;y+=2)for(int x=2;x<sampleSide;x+=2) {
      int count=0;
      for(int yy=std::max(0,y-radius);yy<std::min(sampleSide,y+radius+1);++yy)
        for(int xx=std::max(0,x-radius);xx<std::min(sampleSide,x+radius+1);++xx)
          if((xx-x)*(xx-x)+(yy-y)*(yy-y)<=radius*radius && palette.labels[yy*sampleSide+xx]==k)++count;
      if(count<8)continue;
      const float central=1.F-.08F*std::hypot(float(x-32),float(y-32))/46.F;
      candidates.push_back({x,y,k,accent*count/(count+12.F)*central});
    }
  }
  std::stable_sort(candidates.begin(),candidates.end(),[](const auto& a,const auto& b){return a.score>b.score;});
  Palette result;result.count=0;
  std::array<Candidate,3> chosen{};
  for(const auto& candidate:candidates) {
    if(result.count==3 || (result.count && (palette.count==1 || candidate.score<candidates.front().score*.7F)))break;
    bool overlaps=false;
    for(int k=0;k<result.count;++k)if(std::hypot(float(candidate.x-chosen[k].x),float(candidate.y-chosen[k].y))<radius*2.4F)overlaps=true;
    if(overlaps)continue;
    const int k=result.count++;chosen[k]=candidate;result.colours[k]=palette.colours[candidate.colour];
    for(int i:palette.members[candidate.colour]) {
      const int x=i%sampleSide,y=i/sampleSide;
      if((x-candidate.x)*(x-candidate.x)+(y-candidate.y)*(y-candidate.y)>radius*radius)continue;
      result.members[k].push_back(i);
    }
    // Keep a small connected highlight whole instead of cutting a circular
    // hole through it. Large background components retain the local focus.
    std::array<bool,sampleCount> visited{};
    std::vector<int> connected{result.members[k].front()};visited[connected.front()]=true;
    for(std::size_t at=0;at<connected.size() && connected.size()<=sampleCount/5;++at) {
      const int i=connected[at],x=i%sampleSide,y=i/sampleSide;
      for(const auto& [dx,dy]:std::array<std::pair<int,int>,4>{{{-1,0},{1,0},{0,-1},{0,1}}}) {
        const int xx=x+dx,yy=y+dy,next=yy*sampleSide+xx;
        if(xx<0 || xx>=sampleSide || yy<0 || yy>=sampleSide || visited[next] || palette.labels[next]!=candidate.colour)continue;
        visited[next]=true;connected.push_back(next);
      }
    }
    if(connected.size()<=sampleCount/5 && connected.size()>=result.members[k].size())result.members[k]=std::move(connected);
    for(int i:result.members[k]) {
      result.centres[k][0]+=(i%sampleSide+.5F)/sampleSide;result.centres[k][1]+=(i/sampleSide+.5F)/sampleSide;
    }
    for(float& coordinate:result.centres[k])coordinate/=result.members[k].size();
  }
  return result;
}
int fitNumber(const std::string& fit) {return fit=="cover"?0:fit=="contain"?1:fit=="center"?3:2;}
void uniforms(GLuint id,const TransitionNode& node,const CustomDrawContext& c) {
  glUseProgram(id);auto loc=[id](const char* name){return glGetUniformLocation(id,name);};
  const auto old=node.previous.valid()?node.previous:node.current;
  glUniform2f(loc("surface_size"),c.surfaceWidth,c.surfaceHeight);glUniform2f(loc("size"),c.width,c.height);
  glUniformMatrix3fv(loc("transform"),1,GL_FALSE,c.transform.m.data());
  glUniform2f(loc("pixel_scale"),c.pixelScaleX,c.pixelScaleY);
  glUniform2f(loc("current_size"),node.current.width,node.current.height);glUniform2f(loc("previous_size"),old.width,old.height);
  glUniform1i(loc("current_fit"),fitNumber(node.mode));glUniform1i(loc("previous_fit"),fitNumber(node.previousMode));
  glUniform1f(loc("progress"),node.previous.valid()?node.progress:1);glUniform1f(loc("opacity"),c.opacity);
  glUniform1i(loc("opaque_stage"),node.opaqueStage);glUniform1i(loc("transparent_target"),node.transparentTarget);
  glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,node.current.id.value());glUniform1i(loc("incoming"),0);
  glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_2D,old.id.value());glUniform1i(loc("outgoing"),1);
  glActiveTexture(GL_TEXTURE0);
}
void quad(GLuint id) {
  const GLfloat points[]{0,0,1,0,0,1,0,1,1,0,1,1};
  const auto attr=static_cast<GLuint>(glGetAttribLocation(id,"point"));
  glBindBuffer(GL_ARRAY_BUFFER,0);glVertexAttribPointer(attr,2,GL_FLOAT,GL_FALSE,0,points);glEnableVertexAttribArray(attr);
  glDrawArrays(GL_TRIANGLES,0,6);glDisableVertexAttribArray(attr);
}
struct RestoreTarget {
  GLint framebuffer=0,viewport[4]{};
  bool scissor=false;
  RestoreTarget(){glGetIntegerv(GL_FRAMEBUFFER_BINDING,&framebuffer);glGetIntegerv(GL_VIEWPORT,viewport);scissor=glIsEnabled(GL_SCISSOR_TEST);}
  ~RestoreTarget(){glBindFramebuffer(GL_FRAMEBUFFER,framebuffer);glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);if(scissor)glEnable(GL_SCISSOR_TEST);glActiveTexture(GL_TEXTURE0);}
};
struct SampleKey {
  unsigned from,to;
  int fromWidth,fromHeight,toWidth,toHeight;
  float width,height,scaleX,scaleY;
  std::string fromFit,toFit;
  bool transparent;
  bool operator==(const SampleKey&) const = default;
};
class SwarmProgram final:public RenderExtension {
public:
  ShaderProgram backdrop,points,sampling;
  GLuint sampleTexture=0,sampleFramebuffer=0,particles=0,focusTexture=0;
  std::optional<SampleKey> key;
  float lastProgress=-1;
  std::array<Colour,4> fromColours{},toColours{};
  std::array<Point,4> fromCentres{},toCentres{};
  Colour sourceFill{};
  int focusCount=1;
  void destroy() override {
    backdrop.destroy();points.destroy();sampling.destroy();
    if(sampleTexture)glDeleteTextures(1,&sampleTexture);
    if(sampleFramebuffer)glDeleteFramebuffers(1,&sampleFramebuffer);
    if(particles)glDeleteBuffers(1,&particles);
    if(focusTexture)glDeleteTextures(1,&focusTexture);
    sampleTexture=sampleFramebuffer=particles=focusTexture=0;key.reset();
  }
  void abandon() noexcept override {
    backdrop.abandon();points.abandon();sampling.abandon();
    sampleTexture=sampleFramebuffer=particles=focusTexture=0;key.reset();lastProgress=-1;
  }
  void initialize() {
    if(!backdrop.isValid())backdrop.create(transitionVertex,(std::string(transitionFragment)+std::string(studio::particle_swarm)).c_str());
    if(!points.isValid())points.create(std::string(studio::particle_vertex).c_str(),(std::string(transitionFragment)+std::string(studio::particle_fragment)).c_str());
    if(!sampling.isValid())sampling.create(R"(
precision highp float;
attribute vec2 point;
varying vec2 uv;
void main(){uv=point;gl_Position=vec4(point*2.0-1.0,0.0,1.0);}
)",(std::string(transitionFragment)+R"(
void main(){gl_FragColor=uv.y<0.5?fitted(outgoing,previous_size,previous_fit,vec2(uv.x,uv.y*2.0)):incomingColor(vec2(uv.x,(uv.y-0.5)*2.0));}
)").c_str());
  }
  void prepare(const TransitionNode& node,const CustomDrawContext& c) {
    const auto& old=node.previous;
    SampleKey next{old.id.value(),node.current.id.value(),old.width,old.height,node.current.width,node.current.height,
      c.width,c.height,c.pixelScaleX,c.pixelScaleY,node.previousMode,node.mode,node.transparentTarget};
    const bool restart=node.progress<lastProgress;lastProgress=node.progress;
    if(key && *key==next && !restart)return;
    std::array<unsigned char,sampleCount*2*4> samples;
    {
      RestoreTarget restore;
      if(!sampleTexture) {
        glGenTextures(1,&sampleTexture);glActiveTexture(GL_TEXTURE2);glBindTexture(GL_TEXTURE_2D,sampleTexture);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,sampleSide,sampleSide*2,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
        glGenFramebuffers(1,&sampleFramebuffer);
      }
      glBindFramebuffer(GL_FRAMEBUFFER,sampleFramebuffer);
      glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,sampleTexture,0);
      if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)throw std::runtime_error("Particle colour sampling framebuffer unavailable");
      glViewport(0,0,sampleSide,sampleSide*2);glDisable(GL_SCISSOR_TEST);
      uniforms(sampling.id(),node,c);quad(sampling.id());
      // One small readback per image pair/fit, never per animation frame. This
      // also supports GLES2 devices without vertex texture sampling.
      glReadPixels(0,0,sampleSide,sampleSide*2,GL_RGBA,GL_UNSIGNED_BYTE,samples.data());
    }
    const auto from=highlightRegions(samples.data()),to=highlightRegions(samples.data()+sampleCount*4);
    focusCount=std::max(from.count,to.count);
    for(int k=0;k<4;++k) {
      fromColours[k]=from.colours[k%from.count];fromCentres[k]=from.centres[k%from.count];
      toColours[k]=to.colours[k%to.count];toCentres[k]=to.centres[k%to.count];
    }
    std::array<unsigned char,sampleCount*4> mask{};
    for(int k=0;k<from.count;++k)for(int i:from.members[k])mask[i*4]=255;
    for(int k=0;k<to.count;++k)for(int i:to.members[k])mask[i*4+1]=255;
    // Estimate the surface immediately around the lifted highlights.
    sourceFill.fill(0);int surrounding=0;
    for(int y=0;y<sampleSide;++y)for(int x=0;x<sampleSide;++x) {
      const int i=y*sampleSide+x;if(mask[i*4])continue;
      bool near=false;
      for(int dy=-3;dy<=3 && !near;++dy)for(int dx=-3;dx<=3;++dx) {
        const int xx=x+dx,yy=y+dy;
        if(xx>=0 && xx<sampleSide && yy>=0 && yy<sampleSide && mask[(yy*sampleSide+xx)*4]){near=true;break;}
      }
      if(near){for(int channel=0;channel<3;++channel)sourceFill[channel]+=samples[i*4+channel]/255.F;++surrounding;}
    }
    if(surrounding)for(float& channel:sourceFill)channel/=surrounding;
    else sourceFill=fromColours[0];
    if(!focusTexture)glGenTextures(1,&focusTexture);
    glActiveTexture(GL_TEXTURE2);glBindTexture(GL_TEXTURE_2D,focusTexture);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,sampleSide,sampleSide,0,GL_RGBA,GL_UNSIGNED_BYTE,mask.data());
    glActiveTexture(GL_TEXTURE0);
    std::uint32_t state=0x634a7891;
    auto random=[&](){state^=state<<13;state^=state>>17;state^=state<<5;return (state>>8)*(1.F/16777216.F);};
    std::vector<float> vertices;vertices.reserve(particleCount*8);
    for(int i=0;i<seedParticleCount;++i) {
      const int group=i%focusCount;
      const auto& sources=from.members[group%from.count];
      const int source=sources[std::min(std::size_t(random()*sources.size()),sources.size()-1)];
      const float x=(source%sampleSide+random())/sampleSide,y=(source/sampleSide+random())/sampleSide;
      const auto& targets=to.members[group%to.count];
      const int target=targets[std::min(std::size_t(random()*targets.size()),targets.size()-1)];
      const float tx=(target%sampleSide+random())/sampleSide,ty=(target/sampleSide+random())/sampleSide;
      vertices.insert(vertices.end(),{x,y,tx,ty,float(group),random(),random(),random()});
    }
    // Children share their parent's homes and initial motion. The shader
    // separates each generation smoothly as it is born into the flock.
    for(int generation=1;generation<particleGenerations;++generation)for(int i=0;i<seedParticleCount;++i) {
      const std::size_t parent=i*8;
      for(int component=0;component<8;++component)
        vertices.push_back(vertices[parent+component]+(component==4?generation*4.F:0.F));
    }
    if(!particles)glGenBuffers(1,&particles);
    glBindBuffer(GL_ARRAY_BUFFER,particles);glBufferData(GL_ARRAY_BUFFER,vertices.size()*sizeof(float),vertices.data(),GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER,0);key=std::move(next);
  }
};
}
void drawParticleSwarm(const TransitionNode& node,RenderBackend& backend,const CustomDrawContext& c) {
  auto& program=backend.extension<SwarmProgram>();program.initialize();
  const bool moving=node.previous.valid() && node.progress>0 && node.progress<1;
  if(moving) {
    backend.setBlendMode(RenderBlendMode::Disabled);program.prepare(node,c);
  } else program.lastProgress=node.progress;
  backend.setBlendMode(RenderBlendMode::PremultipliedAlpha);
  const auto base=program.backdrop.id();uniforms(base,node,c);
  glUniform3fv(glGetUniformLocation(base,"source_fill"),1,program.sourceFill.data());
  glUniform2fv(glGetUniformLocation(base,"to_centres[0]"),4,program.toCentres[0].data());
  glUniform1i(glGetUniformLocation(base,"focus_count"),program.focusCount);
  glActiveTexture(GL_TEXTURE2);glBindTexture(GL_TEXTURE_2D,program.focusTexture);glUniform1i(glGetUniformLocation(base,"swarm_focus"),2);glActiveTexture(GL_TEXTURE0);
  quad(base);
  if(!moving)return;
  const auto id=program.points.id();uniforms(id,node,c);
  glUniform3fv(glGetUniformLocation(id,"from_colours[0]"),4,program.fromColours[0].data());
  glUniform3fv(glGetUniformLocation(id,"to_colours[0]"),4,program.toColours[0].data());
  glUniform2fv(glGetUniformLocation(id,"from_centres[0]"),4,program.fromCentres[0].data());
  glUniform2fv(glGetUniformLocation(id,"to_centres[0]"),4,program.toCentres[0].data());
  const auto homes=static_cast<GLuint>(glGetAttribLocation(id,"homes")),seed=static_cast<GLuint>(glGetAttribLocation(id,"flock_seed"));
  glBindBuffer(GL_ARRAY_BUFFER,program.particles);
  glVertexAttribPointer(homes,4,GL_FLOAT,GL_FALSE,8*sizeof(float),nullptr);
  glVertexAttribPointer(seed,4,GL_FLOAT,GL_FALSE,8*sizeof(float),reinterpret_cast<void*>(4*sizeof(float)));
  const int generations=std::clamp(1+int(std::ceil((node.progress-.16F)/.035F)),1,particleGenerations);
  glEnableVertexAttribArray(homes);glEnableVertexAttribArray(seed);glDrawArrays(GL_POINTS,0,seedParticleCount*generations);
  glDisableVertexAttribArray(homes);glDisableVertexAttribArray(seed);glBindBuffer(GL_ARRAY_BUFFER,0);
}
}
