/*
 * ViLE - Visual Library Engine
 * Copyright (c) 2010-2011, ViLE Team (team@vilevn.org)
 * All rights reserved.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 3 of the License.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */
/*
 *  IkuraDroid modification notice - 2026
 *
 *  This file is modified for IkuraDroid (su.viende.ikuradroid) - the
 *  ViLE-based Android visual novel player - and differs from the
 *  original ViLE 0.4.13 source.
 *
 *  Base: ViLE 0.4.13 by the ViLE Team <team@vilevn.org>. The Android
 *  port continues the original VILE for Android (2015-2016) and is
 *  modified for IkuraDroid by the VienDesu! Porting Team
 *  <github.com/VienDesuPorting/ikuradroid>.
 *
 *  Distributed under the same GNU GPL (version 3) as the original
 *  ViLE; this notice supplements the original copyright.
 */

#include "ebase.h"
#include "../common/config.h"

#ifdef __ANDROID__
#include <GLES2/gl2.h>
#endif

// The SDL GLES2 renderer exposes its target texture through SDL_GL_BindTexture.
// Keep these objects tied to the EGL context: Android can replace the GL
// context when the activity is paused or its surface is recreated.
struct BicubicResources {
#ifdef __ANDROID__
	SDL_GLContext context;
	GLuint program;
	GLuint vbo;
	GLint position;
	GLint texcoord;
	GLint sampler;
	GLint texel_size;
	GLint tex_scale;
	BicubicResources() : context(NULL), program(0), vbo(0),
		position(-1), texcoord(-1), sampler(-1),
		texel_size(-1), tex_scale(-1) {}
#else
	BicubicResources() {}
#endif
};

#ifdef __ANDROID__
static GLuint CompileBicubicShader(GLenum type,const char *source){
	GLuint shader=glCreateShader(type);
	if(!shader){
		return 0;
	}
	glShaderSource(shader,1,&source,NULL);
	glCompileShader(shader);
	GLint compiled=GL_FALSE;
	glGetShaderiv(shader,GL_COMPILE_STATUS,&compiled);
	if(!compiled){
		char log[1024]={0};
		GLsizei length=0;
		glGetShaderInfoLog(shader,sizeof(log),&length,log);
		LogError("Bicubic: shader compile failed: %s",log);
		glDeleteShader(shader);
		return 0;
	}
	return shader;
}

static bool CreateBicubicResources(BicubicResources *resources){
	SDL_GLContext current=SDL_GL_GetCurrentContext();
	if(!current){
		LogError("Bicubic: no current GLES context");
		return false;
	}
	if(resources->context!=current){
		// GL names from the previous context are no longer valid here.
		resources->context=current;
		resources->program=0;
		resources->vbo=0;
	}
	if(resources->program && resources->vbo){
		return true;
	}
	GLint highpRange[2]={0,0};
	GLint highpPrecision=0;
	glGetShaderPrecisionFormat(GL_FRAGMENT_SHADER,GL_HIGH_FLOAT,
			highpRange,&highpPrecision);
	if(highpPrecision<16){
		LogError("Bicubic: fragment highp precision unavailable; using Linear");
		return false;
	}

	static const char *vertexSource=
		"attribute vec2 aPosition;\n"
		"attribute vec2 aTexCoord;\n"
		"uniform vec2 uTexScale;\n"
		"varying vec2 vTexCoord;\n"
		"void main(){\n"
		"  gl_Position=vec4(aPosition,0.0,1.0);\n"
		"  vTexCoord=aTexCoord*uTexScale;\n"
		"}\n";

	// Catmull-Rom reconstruction. Its negative side lobes cannot be
	// represented exactly by a smaller set of positive-weight bilinear
	// samples, so use the exact separable 4x4 (16 tap) kernel.
	static const char *fragmentSource=
		"precision highp float;\n"
		"uniform sampler2D uTexture;\n"
		"uniform vec2 uTexelSize;\n"
		"varying vec2 vTexCoord;\n"
		"vec4 cubicWeights(float t){\n"
		"  float t2=t*t; float t3=t2*t;\n"
		"  return vec4(-0.5*t+t2-0.5*t3,\n"
		"              1.0-2.5*t2+1.5*t3,\n"
		"              0.5*t+2.0*t2-1.5*t3,\n"
		"             -0.5*t2+0.5*t3);\n"
		"}\n"
		"void main(){\n"
		"  vec2 p=vTexCoord/uTexelSize-vec2(0.5);\n"
		"  vec2 base=floor(p);\n"
		"  vec2 f=fract(p);\n"
		"  vec4 wx=cubicWeights(f.x);\n"
		"  vec4 wy=cubicWeights(f.y);\n"
		"  vec2 p00=(base+vec2(-1.0,-1.0)+vec2(0.5))*uTexelSize;\n"
		"  vec2 p10=(base+vec2( 0.0,-1.0)+vec2(0.5))*uTexelSize;\n"
		"  vec2 p20=(base+vec2( 1.0,-1.0)+vec2(0.5))*uTexelSize;\n"
		"  vec2 p30=(base+vec2( 2.0,-1.0)+vec2(0.5))*uTexelSize;\n"
		"  vec4 c0=texture2D(uTexture,p00)*wx.x"
		"         +texture2D(uTexture,p10)*wx.y"
		"         +texture2D(uTexture,p20)*wx.z"
		"         +texture2D(uTexture,p30)*wx.w;\n"
		"  vec2 p01=(base+vec2(-1.0,0.0)+vec2(0.5))*uTexelSize;\n"
		"  vec2 p11=(base+vec2( 0.0,0.0)+vec2(0.5))*uTexelSize;\n"
		"  vec2 p21=(base+vec2( 1.0,0.0)+vec2(0.5))*uTexelSize;\n"
		"  vec2 p31=(base+vec2( 2.0,0.0)+vec2(0.5))*uTexelSize;\n"
		"  vec4 c1=texture2D(uTexture,p01)*wx.x"
		"         +texture2D(uTexture,p11)*wx.y"
		"         +texture2D(uTexture,p21)*wx.z"
		"         +texture2D(uTexture,p31)*wx.w;\n"
		"  vec2 p02=(base+vec2(-1.0,1.0)+vec2(0.5))*uTexelSize;\n"
		"  vec2 p12=(base+vec2( 0.0,1.0)+vec2(0.5))*uTexelSize;\n"
		"  vec2 p22=(base+vec2( 1.0,1.0)+vec2(0.5))*uTexelSize;\n"
		"  vec2 p32=(base+vec2( 2.0,1.0)+vec2(0.5))*uTexelSize;\n"
		"  vec4 c2=texture2D(uTexture,p02)*wx.x"
		"         +texture2D(uTexture,p12)*wx.y"
		"         +texture2D(uTexture,p22)*wx.z"
		"         +texture2D(uTexture,p32)*wx.w;\n"
		"  vec2 p03=(base+vec2(-1.0,2.0)+vec2(0.5))*uTexelSize;\n"
		"  vec2 p13=(base+vec2( 0.0,2.0)+vec2(0.5))*uTexelSize;\n"
		"  vec2 p23=(base+vec2( 1.0,2.0)+vec2(0.5))*uTexelSize;\n"
		"  vec2 p33=(base+vec2( 2.0,2.0)+vec2(0.5))*uTexelSize;\n"
		"  vec4 c3=texture2D(uTexture,p03)*wx.x"
		"         +texture2D(uTexture,p13)*wx.y"
		"         +texture2D(uTexture,p23)*wx.z"
		"         +texture2D(uTexture,p33)*wx.w;\n"
		"  gl_FragColor=c0*wy.x+c1*wy.y+c2*wy.z+c3*wy.w;\n"
		"}\n";

	GLuint vertex=CompileBicubicShader(GL_VERTEX_SHADER,vertexSource);
	GLuint fragment=CompileBicubicShader(GL_FRAGMENT_SHADER,fragmentSource);
	if(!vertex || !fragment){
		if(vertex) glDeleteShader(vertex);
		if(fragment) glDeleteShader(fragment);
		return false;
	}

	GLuint program=glCreateProgram();
	glAttachShader(program,vertex);
	glAttachShader(program,fragment);
	// The SDL GLES2 renderer uses attributes 0..2. GLES2 guarantees at
	// least eight attribute slots, so reserve 6 and 7 for this final pass.
	glBindAttribLocation(program,6,"aPosition");
	glBindAttribLocation(program,7,"aTexCoord");
	glLinkProgram(program);
	glDeleteShader(vertex);
	glDeleteShader(fragment);

	GLint linked=GL_FALSE;
	glGetProgramiv(program,GL_LINK_STATUS,&linked);
	if(!linked){
		char log[1024]={0};
		GLsizei length=0;
		glGetProgramInfoLog(program,sizeof(log),&length,log);
		LogError("Bicubic: program link failed: %s",log);
		glDeleteProgram(program);
		return false;
	}

	resources->position=glGetAttribLocation(program,"aPosition");
	resources->texcoord=glGetAttribLocation(program,"aTexCoord");
	resources->sampler=glGetUniformLocation(program,"uTexture");
	resources->texel_size=glGetUniformLocation(program,"uTexelSize");
	resources->tex_scale=glGetUniformLocation(program,"uTexScale");
	if(resources->position<0 || resources->texcoord<0 ||
			resources->sampler<0 || resources->texel_size<0 ||
			resources->tex_scale<0){
		LogError("Bicubic: required shader attributes/uniforms are missing");
		glDeleteProgram(program);
		return false;
	}

	const GLfloat quad[]={
		-1.0f,-1.0f, 0.0f,1.0f,
		 1.0f,-1.0f, 1.0f,1.0f,
		-1.0f, 1.0f, 0.0f,0.0f,
		 1.0f, 1.0f, 1.0f,0.0f
	};
	GLuint vbo=0;
	glGenBuffers(1,&vbo);
	if(!vbo){
		glDeleteProgram(program);
		LogError("Bicubic: could not allocate quad VBO");
		return false;
	}
	glBindBuffer(GL_ARRAY_BUFFER,vbo);
	glBufferData(GL_ARRAY_BUFFER,sizeof(quad),quad,GL_STATIC_DRAW);
	glBindBuffer(GL_ARRAY_BUFFER,0);

	resources->program=program;
	resources->vbo=vbo;
	return true;
}

static bool DrawBicubicTexture(BicubicResources *resources,
		SDL_Texture *texture,int width,int height){
	if(!resources || !texture || width<1 || height<1){
		return false;
	}
	if(SDL_RenderFlush(EDLRenderer)!=0){
		LogError("Bicubic: SDL_RenderFlush failed: %s",SDL_GetError());
		return false;
	}

	// The GLES2 backend applies its cached viewport lazily, only at its
	// own draw calls (GLES2_SetDrawState): after the widget pass last
	// drew into the native game-resolution target, the real GL viewport
	// still covers that target area only, and a raw quad draw would park
	// the unscaled frame in the corner of the screen (GL origin is
	// bottom-left). The quad needs the viewport set explicitly for this
	// final pass: the letterbox area the logical size (fit) maps the
	// game frame to, computed the way SDL_RenderSetLogicalSize does it.
	int outw=0,outh=0;
	if(SDL_GetRendererOutputSize(EDLRenderer,&outw,&outh)!=0 ||
			outw<1 || outh<1){
		LogError("Bicubic: could not query output size: %s",SDL_GetError());
		return false;
	}
	SDL_Rect dest={0,0,outw,outh};
	double sx=(double)outw/width;
	double sy=(double)outh/height;
	double scale=(sx<sy)?sx:sy;
	dest.w=(int)((double)width*scale+0.5);
	dest.h=(int)((double)height*scale+0.5);
	dest.x=(outw-dest.w)/2;
	dest.y=(outh-dest.h)/2;

	// Save state before SDL_GL_BindTexture changes the active GL binding.
	GLint oldProgram=0,oldBuffer=0,oldActiveTexture=GL_TEXTURE0;
	GLint oldTexture=0;
	GLint posEnabled=GL_FALSE,uvEnabled=GL_FALSE;
	GLboolean oldBlend=glIsEnabled(GL_BLEND);
	GLboolean oldScissor=glIsEnabled(GL_SCISSOR_TEST);
	GLboolean oldDepth=glIsEnabled(GL_DEPTH_TEST);
	GLboolean oldCull=glIsEnabled(GL_CULL_FACE);
	glGetIntegerv(GL_CURRENT_PROGRAM,&oldProgram);
	glGetIntegerv(GL_ARRAY_BUFFER_BINDING,&oldBuffer);
	glGetIntegerv(GL_ACTIVE_TEXTURE,&oldActiveTexture);
	glActiveTexture(GL_TEXTURE0);
	glGetIntegerv(GL_TEXTURE_BINDING_2D,&oldTexture);
	glGetVertexAttribiv(resources->position,GL_VERTEX_ATTRIB_ARRAY_ENABLED,&posEnabled);
	glGetVertexAttribiv(resources->texcoord,GL_VERTEX_ATTRIB_ARRAY_ENABLED,&uvEnabled);

	float texw=1.0f,texh=1.0f;
	if(SDL_GL_BindTexture(texture,&texw,&texh)!=0){
		glBindTexture(GL_TEXTURE_2D,(GLuint)oldTexture);
		glActiveTexture((GLenum)oldActiveTexture);
		LogError("Bicubic: SDL_GL_BindTexture unavailable: %s",SDL_GetError());
		return false;
	}

	glDisable(GL_BLEND);
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_CULL_FACE);
	glUseProgram(resources->program);
	glBindBuffer(GL_ARRAY_BUFFER,resources->vbo);
	glEnableVertexAttribArray(resources->position);
	glEnableVertexAttribArray(resources->texcoord);
	glVertexAttribPointer(resources->position,2,GL_FLOAT,GL_FALSE,
			4*sizeof(GLfloat),(const GLvoid*)0);
	glVertexAttribPointer(resources->texcoord,2,GL_FLOAT,GL_FALSE,
			4*sizeof(GLfloat),(const GLvoid*)(2*sizeof(GLfloat)));
	glUniform1i(resources->sampler,0);
	glUniform2f(resources->texel_size,
			1.0f/(width*texw),1.0f/(height*texh));
	glUniform2f(resources->tex_scale,texw,texh);
	GLint oldViewport[4]={0,0,0,0};
	glGetIntegerv(GL_VIEWPORT,oldViewport);
	glViewport(dest.x,dest.y,dest.w,dest.h);
	glDrawArrays(GL_TRIANGLE_STRIP,0,4);
	GLenum drawError=glGetError();
	glViewport(oldViewport[0],oldViewport[1],oldViewport[2],oldViewport[3]);

	SDL_GL_UnbindTexture(texture);
	glBindTexture(GL_TEXTURE_2D,(GLuint)oldTexture);
	glActiveTexture((GLenum)oldActiveTexture);
	glBindBuffer(GL_ARRAY_BUFFER,(GLuint)oldBuffer);
	glUseProgram((GLuint)oldProgram);
	if(posEnabled) glEnableVertexAttribArray(resources->position);
	else glDisableVertexAttribArray(resources->position);
	if(uvEnabled) glEnableVertexAttribArray(resources->texcoord);
	else glDisableVertexAttribArray(resources->texcoord);
	if(oldBlend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
	if(oldScissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
	if(oldDepth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
	if(oldCull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);

	if(drawError!=GL_NO_ERROR){
		LogError("Bicubic: GLES draw failed (0x%04x)",(unsigned int)drawError);
		return false;
	}
	return true;
}
#endif

static void DestroyBicubicResources(BicubicResources *resources){
#ifdef __ANDROID__
	if(resources && resources->context &&
			resources->context==SDL_GL_GetCurrentContext()){
		if(resources->vbo) glDeleteBuffers(1,&resources->vbo);
		if(resources->program) glDeleteProgram(resources->program);
	}
#endif
	delete resources;
}


/*! \brief Prepares game surface and other primitives
 *	\param Width The games native width
 *	\param Height The games native height
 */
EngineBase::EngineBase(int Width,int Height){
	// Store metrics
	width=Width;
	height=Height;

	// Load core group
	widget_head=new Group(0);
	animations=new Group(0);
	widget_focus=0;

	// Set defaults
	hidemouse=0;
	fullscreen=false;
	shutdown=false;
	transition_type=VT_NONE;
	renderer=new Renderer(widget_head,animations,Width,Height);
	EDLrendererTex = new EDLTexture();
	EDLrendererTex->createTarget(Width,Height);

	EDLrendererTex->setAsRenderTarget();
	boxRGBA(EDLRenderer, 0, 0, 640,480,0x00,0x00,0x00,0xFF);
	SDL_SetRenderTarget( EDLRenderer, NULL );

	mx=400;my=300;

	// xBRZ remains a CPU readback pass; Bicubic samples the composed
	// render target directly through GLES2.
	upscale_active=(Cfg::Video::Upscaler=="xbrz");
	upscale_factor=0;
	upscale_texture=0;
	upscale_frame=0;
	upscale_scaled=0;
	bicubic_active=(Cfg::Video::Upscaler=="bicubic");
	bicubic_failed=false;
	bicubic_resources=new BicubicResources();
}

/*! \brief Free objects from ram
 */
EngineBase::~EngineBase(){
	LogVerbose("Closing managed widgets");
	delete renderer;
	delete EDLrendererTex;
	// Post-compose upscaler scratch
	if(upscale_texture){
		SDL_DestroyTexture(upscale_texture);
	}
	if(upscale_frame){
		SDL_FreeSurface(upscale_frame);
	}
	if(upscale_scaled){
		SDL_FreeSurface(upscale_scaled);
	}
	DestroyBicubicResources(bicubic_resources);
	widget_head->DestroyGroup();
	delete widget_head;
	animations->DestroyGroup();
	delete animations;
	LogVerbose("Engine is terminated");
}

/*! \brief Asserts an indexed layer
 *  \param Layer Indexed layer
 */
Group *EngineBase::GetLayer(int Layer){
	// Assert layer
	while(!widget_head->GetGroup(Layer)){
		new Group(widget_head,Layer);
	}
	return widget_head->GetGroup(Layer);
}

/*! \brief Gets an indexed widget
 *  \param Layer Index of layer to get widget from
 *  \param Index Index of widget to retrieve
 *  \returns Indexed widget or NULL if failed
 */
Widget *EngineBase::GetWidget(int Layer,int Index){
	Group *gptr=widget_head->GetGroup(Layer);
	if(gptr){
		return gptr->GetWidget(Index);
	}
	else{
		return 0;
	}
}

/*! \brief Checks wether a widget is still active
 *  \param WidgetPtr Pointer to widget
 *  \return True if the widget still exists
 */
bool EngineBase::CheckWidget(Widget *WidgetPtr){
	return widget_head->CheckWidget(WidgetPtr);
}

/*! \brief Checks wether a shutdown has been confirmed by the user
 *  \return True if the user has verified a shutdown request
 */
bool EngineBase::GetShutdown(){
	return shutdown;
}

/*! \brief Checks wether game is running in fullscreen mode
 *  \return True if fullscreen mode is enabled
 */
bool EngineBase::GetFullscreen(){
	return fullscreen;
}

/*! \brief Toggles fullscreen mode
 */
void EngineBase::SetFullscreen(){

	SetFullscreen(!fullscreen);
}

void EngineBase::updateRenderWindow(SDL_Window* win)
{
    window = win;
    renderer->setWindow(win);
    renderer->UpdateResolution();
}

/*! \brief Sets fullscreen mode
 *  \param Fullscreen True for fullscreen mode
 */
void EngineBase::SetFullscreen(bool Fullscreen){

 SDL_SetWindowFullscreen( window, Fullscreen );

}

/*! \brief Registers a transition to use for the next refresh
 *  \param Transition Transition to use
 *  \param Duration Length of transition in milliseconds
 */
void EngineBase::SetTransition(VN_TRANSITIONS Transition,
		Uint32 Duration,SDL_Rect *Rect){
	transition_type=Transition;
	transition_time=Duration;
	if(Rect){
		transition_rect=*Rect;
	}
	else{
		EDL_SETRECT(transition_rect,0,0,width,height);
	}
}

/*! \brief Registers the default transition to use for the next refresh
 */
void EngineBase::SetTransition(SDL_Rect *Rect){
	transition_type=VT_RANDOM;
	transition_time=500;
	if(Rect){
		transition_rect=*Rect;
	}
	else{
		EDL_SETRECT(transition_rect,0,0,width,height);
	}
}

/*! \brief Drops and deletes currently running animation or effect
 *  \return True if an animation was dropped from the queue
 */
bool EngineBase::DestroyAnimation(){
	bool retval=false;
	if(animations->GetWidgetCount()){
		// Cancel running animation
		int n=animations->GetWidgetCount()-1;
		Animation *aptr=(Animation*)animations->GetWidget(n);
		if(aptr){
			animations->DestroyWidget(aptr);
			retval=true;
		}
	}
	return retval;
}

/*! \brief Skips currently running animation or effect
 *  \return True if an animation was skipped
 *
 *  No widgets will be freed or deleted by this call, it will only affect
 *  the topmost object which will remain on top until the next repaint. This
 *  asserts that the last frame in the animation is painted onto the screen
 *  before any subsequent animations. Use FlushAnimations() to drop animations
 *  entirely.
 */
bool EngineBase::SkipAnimation(){
	bool retval=false;
	if(animations->GetWidgetCount()){
		// Cancel running animation
		int n=animations->GetWidgetCount()-1;
		Animation *aptr=(Animation*)animations->GetWidget(n);
		if(aptr){
			aptr->Skip();
			retval=true;
		}
	}
	return retval;
}

/*! \brief Halt normal processing while animating a widget
 *  \param WidgetPtr Widget to be animated
 *
 *  Several widgets can be queued for animation. Graphic is not persistent
 *  and will disappear when the animation has completed unless it has been
 *  drawn into the parent widget.
 *
 *  Other widgets will not be repainted until all animation has completed.
 */
void EngineBase::AddAnimation(Animation *WidgetPtr){
	animations->AddWidget(WidgetPtr);
}

/*! \brief Adds a widget to a specified layer
 *  \param WidgetPtr GUI component to add to the engine
 *  \param Layer Logical layer to add to (0=Top layer)
 *  \param Position Logical position to add to (0=Top position)
 *
 *  The layer index will be asserted, but the position will not be padded
 */
void EngineBase::AddWidget(Widget *WidgetPtr,int Layer,int Position){
	// Assert layer
	while(!widget_head->GetGroup(Layer)){
		new Group(widget_head,Layer);
	}

	// Get layer and iterate to the right position
	Group *wg=GetLayer(Layer);
	wg->AddWidget(WidgetPtr,Position);
	if(widget_head->CheckWidget(widget_focus)){
		if(WidgetPtr->GetVisible() && WidgetPtr->GetHittable()){
			widget_focus->FocusLeave();
			widget_focus=WidgetPtr;
			widget_focus->FocusEnter();
		}
	}
}

/*! \brief Destroy a specified widget within a specific layer
 *  \param Pointer of Widget to destroy
 *  \param Layer Index of parent layer
 */
void EngineBase::DestroyWidget(Widget *WidgetPtr,int Layer){
	Group *wg=GetLayer(Layer);
	if(wg){
		wg->DestroyWidget(WidgetPtr);
	}
}

/*! \brief Destroy a specified widget within any layer
 *  \param Pointer of Widget to destroy
 */
void EngineBase::DestroyWidget(Widget *WidgetPtr){
	for(int i=0;widget_head->GetGroup(i);i++){
		for(int j=0;GetWidget(i,j);j++){
			Widget *wptr=GetWidget(i,j);
			if(wptr==WidgetPtr){
				Group *gptr=widget_head->GetGroup(i);
				if(gptr){
					gptr->DestroyWidget(WidgetPtr);
					return;
				}
			}
		}
	}
}

/*! \brief Destroys all the widgets in a given layer
 *  \param Layer Layer to flush
 */
void EngineBase::DestroyLayer(int Layer){
	Group *wg=GetLayer(Layer);
	if(wg){
		wg->DestroyGroup();
	}
}

/*! \brief Shows or hides all the widgets in a given layer
 *  \param Layer Layer to show or hide
 *  \param Visible True to show widgets
 */
void EngineBase::ShowLayer(int Layer,bool Visible){
	Group *wg=GetLayer(Layer);
	Widget *wb=wg->GetWidget(0);
	while(wb){
		wb->SetVisible(Visible);
		wb=wb->NextPtr;
	}
}

/*! \brief Limits the framerate and relieves CPU by sleeping
 *  \param Framerate Framerate to lock into (1s/Framerate)
 */
void EngineBase::LimitFramerate(int Framerate){
	static Uint32 lastreport=SDL_GetTicks();
	static Uint32 sleeptime=0;
	static Uint32 sleeptick=0;
	static Uint32 lasttick=SDL_GetTicks();
	static Uint32 framecount=0;
	framecount++;
	Uint32 duration=(Uint32)((double)framecount*(1000.0/(double)Framerate));
	Uint32 nowtick=SDL_GetTicks();
	Uint32 endtick=lasttick+duration;
	if(Cfg::System::Verbose && nowtick>=lastreport+30000){
		// Report sleep/wake statistics
		Uint32 waketime=nowtick-lastreport;
		double wakepercent=(sleeptime/(double)waketime)*100;
		LogVerbose("Slept %d mS of %d mS (%f%%) in %d turns (%d mS per turn)",
				sleeptime,waketime,wakepercent,sleeptick,sleeptime/sleeptick);
		lastreport=nowtick;
		sleeptime=0;
		sleeptick=0;
	}
	if(nowtick<=endtick){
		// Relieve CPU
		SDL_Delay(endtick-nowtick);
		sleeptime+=endtick-nowtick;
		sleeptick++;
	}
	else{
		// Adjust timer without sleeping
		lasttick=nowtick;
		framecount=0;
	}
}

/*! \brief Relocates the mouse cursor to the given coordinates
 *  \param X Screen coordinate (Native resolution)
 *  \param Y Screen coordinate (Native resolution)
 *
 *  Just use SDL_WarpMouse directly if you want the cursor to physical
 *  coordinates rather than operating at the game resolution.
 */
void EngineBase::CursorWarp(int X,int Y){
	//SDL_Surface *screen=SDL_GetVideoSurface();
	//if(screen){
	//	int x=X*(screen->w/(double)NativeWidth());
	//	int y=Y*(screen->h/(double)NativeHeight());
	//	SDL_WarpMouse(x,y);
	//}
}

/*! \brief Calculates X position relative to native resolution
 *  \param Screen Screen surface (To get output size)
 *  \param X Screen coordinate
 *  \return X coordinate for native resolution
 */
int EngineBase::GetRelativeX(SDL_Surface *Screen,int X){
	int retval=X;
	if(Screen){
		double r=NativeWidth()/(double)Screen->w;
		retval=X*r;
	}
	return retval;
}

/*! \brief Calculates Y position relative to native resolution
 *  \param Screen Screen surface (To get output size)
 *  \param Y Screen coordinate
 *  \return Y coordinate for native resolution
 */
int EngineBase::GetRelativeY(SDL_Surface *Screen,int Y){
	int retval=Y;
	if(Screen){
		double r=NativeHeight()/(double)Screen->h;
		retval=Y*r;
	}
	return retval;
}

/*! \brief Passes ticks into the engine and regulates framerate
 *
 *  Ticks will not be passed into the client engine if there are animations
 *  currently running.
 *
 *  Must be called at each iteration loop
 */
void EngineBase::EventHostTick(){
	// Process engine ticks
	if(!animations->GetWidgetCount()){
		if(!EventGameTick()){
#if ENGINE_PROCESSTICKS
			Uint32 t=SDL_GetTicks();
			while(!EventGameProcess() && t+ENGINE_PROCESSTICKS>SDL_GetTicks());
			//LogDebug("Processed: %d",SDL_GetTicks()-t);
#else
			EventGameProcess();
#endif
		}
	}

	// Process widget ticks
	static Uint32 lasttick=SDL_GetTicks();
	Uint32 now=SDL_GetTicks();
	if(now<lasttick || now-lasttick>=100){
		lasttick=now;
		Group *gptr=widget_head->GetGroup(0);
		while(gptr){
			Widget *wptr=gptr->GetWidget(0);
			while(wptr){
				wptr->Tick();
				wptr=wptr->NextPtr;
			}
			gptr=gptr->NextPtr;
		}
	}
	if(Cfg::System::Framerate){
		LimitFramerate(Cfg::System::Framerate);
	}
	render();
}

/*! \brief Paints widgets to a surface
 *  \param Surface Surface to paint widgets onto
 *  \param Toplayer An optional toplayer (To skip dialogboxes etc)
 */
const int FLIP_VERTICAL = 1;
const int FLIP_HORIZONTAL = 2;

Uint32 get_pixel32( SDL_Surface *surface, int x, int y )
{
    //Convert the pixels to 32 bit
    Uint32 *pixels = (Uint32 *)surface->pixels;

    //Get the requested pixel
    return pixels[ ( y * surface->w ) + x ];
}
void put_pixel32( SDL_Surface *surface, int x, int y, Uint32 pixel )
{
    //Convert the pixels to 32 bit
    Uint32 *pixels = (Uint32 *)surface->pixels;

    //Set the pixel
    pixels[ ( y * surface->w ) + x ] = pixel;
}
SDL_Surface *flip_surface( SDL_Surface *surface, int flags )
{
    //Pointer to the soon to be flipped surface
    SDL_Surface *flipped = NULL;

    //If the image is color keyed
    if( surface->flags  )
    {
        flipped = SDL_CreateRGBSurface( SDL_SWSURFACE, surface->w, surface->h, surface->format->BitsPerPixel, surface->format->Rmask, surface->format->Gmask, surface->format->Bmask, 0 );
    }
    //Otherwise
    else
    {
        flipped = SDL_CreateRGBSurface( SDL_SWSURFACE, surface->w, surface->h, surface->format->BitsPerPixel, surface->format->Rmask, surface->format->Gmask, surface->format->Bmask, surface->format->Amask );
    }

    //If the surface must be locked
    if( SDL_MUSTLOCK( surface ) )
    {
        //Lock the surface
        SDL_LockSurface( surface );
    }

    //Go through columns
    for( int x = 0, rx = flipped->w - 1; x < flipped->w; x++, rx-- )
    {
        //Go through rows
        for( int y = 0, ry = flipped->h - 1; y < flipped->h; y++, ry-- )
        {
            //Get pixel
            Uint32 pixel = get_pixel32( surface, x, y );

            //Copy pixel
            if( ( flags & FLIP_VERTICAL ) && ( flags & FLIP_HORIZONTAL ) )
            {
                put_pixel32( flipped, rx, ry, pixel );
            }
            else if( flags & FLIP_HORIZONTAL )
            {
                put_pixel32( flipped, rx, y, pixel );
            }
            else if( flags & FLIP_VERTICAL )
            {
                put_pixel32( flipped, x, ry, pixel );
            }
        }
    }

    //Unlock surface
    if( SDL_MUSTLOCK( surface ) )
    {
        SDL_UnlockSurface( surface );
    }

    //Copy color key
    if( surface->flags )
    {
       // SDL_SetColorKey( flipped, SDL_RLEACCEL , surface->format-> );
    }

    //Return flipped surface
    return flipped;
}

void EngineBase::Paint(SDL_Surface *Surface,VN_LAYERS Toplayer){

    SDL_SetRenderDrawColor(EDLRenderer,0,0,0,255);
    SDL_RenderClear(EDLRenderer);
    EDLrendererTex->setAsRenderTarget();
    // the compose target is a persistent texture and the widgets
    // blend onto it, so whatever it still holds from the previous frame
    // shines through every transparent pixel (dropped background layer,
    // cleared text window). The PC compositor starts each frame from
    // black - do the same before the full-scene paint
    SDL_RenderClear(EDLRenderer);
    renderer->Render(Toplayer);

    SDL_Surface *tsurface=SDL_CreateRGBSurface(SDL_SWSURFACE,Surface->w,Surface->h,32,
                                                0xff000000,0x00ff0000,0x0000ff00,0x000000ff);
    SDL_RenderReadPixels(EDLRenderer,0,SDL_PIXELFORMAT_RGBA8888,tsurface->pixels,tsurface->pitch);
    // Render-target readback orientation varies between backends
    // (bottom-up storage on some GLES2 targets); probe it once instead
    // of assuming a flip
    SDL_Surface *fl=EDL_ReadbackFlipped()?flip_surface(tsurface,FLIP_VERTICAL):tsurface;
    EDL_BlendSurface(fl,0,Surface,0);

    if(fl!=tsurface){
        SDL_FreeSurface(fl);
    }
    SDL_FreeSurface(tsurface);

    SDL_SetRenderTarget( EDLRenderer, NULL );
    EDLrendererTex->render(0, 0);
}


void EngineBase::render(){
	if(Widget::PeekGlobalRefresh()){

		// Paint widgets
		if(transition_type!=VT_NONE){
			// Use a transition effect
			SDL_Surface *s=EDL_CreateSurface(NativeWidth(),NativeHeight());
			renderer->Render();
			SDL_Rect r=transition_rect;
			AddAnimation(new Fade(r,s,r,transition_time));
			SDL_FreeSurface(s);

			// Start animation with a recursive call
			SDL_Event event;
			while(SDL_PollEvent(&event));
			transition_type=VT_NONE;
			render();
		}
		else{
			// Copy surface to display
			//renderer->Update(Screen);
			SDL_SetRenderDrawColor(EDLRenderer,0,0,0,255);
			SDL_RenderClear(EDLRenderer);
			EDLrendererTex->setAsRenderTarget();
			// see Paint() - the widget pass repaints the whole
			// scene and must start from a black target (stale target
			// pixels kept the retired title menu and the prompt text
			// on screen under the new frame). Animations blend onto
			// the frame that is already there and keep the old way
			if(!animations->GetWidgetCount()){
				SDL_RenderClear(EDLRenderer);
			}
			renderer->Update();
			if(upscale_active && RefreshUpscaleFrame()){
				// xBRZ has already presented the frame
			}
			else if(bicubic_active && PresentBicubicFrame()){
				// GPU Bicubic has already presented the frame
			}
			else{
				SDL_SetRenderTarget(EDLRenderer,NULL);
				EDLrendererTex->render(0, 0);
				SDL_RenderPresent(EDLRenderer);
			}
		}
	}
	else
	{
		SDL_SetRenderDrawColor(EDLRenderer,0,0,0,255);
		SDL_RenderClear(EDLRenderer);
		// With the upscaler pass running the last upscaled frame
		// still sits in its streaming texture
		if(upscale_texture){
			SDL_RenderCopy(EDLRenderer,upscale_texture,0,0);
			SDL_RenderPresent(EDLRenderer);
		}
		else if(bicubic_active && PresentBicubicFrame()){
			// Re-present the cached composed target through GLES2
		}
		else{
			EDLrendererTex->render(0, 0);
			SDL_RenderPresent(EDLRenderer);
		}
	}
}

/*! \brief Captures the composed frame and presents an upscaled copy
 *  \return True when the frame was scaled and presented
 *
 *  Runs while EDLrendererTex is still the active render target (the
 *  caller keeps it targeted): the composed native frame is read back,
 *  scaled by xBRZ to an integer multiple of the game resolution and
 *  pushed through a streaming texture of its own, so the GPU-side
 *  logical-size fit only closes a small gap instead of stretching one
 *  native pixel over several screen pixels. The factor follows the
 *  letterbox viewport: when the viewport does not even hold two
 *  native pixels per game pixel the pass retires itself - a final
 *  downscale would cost latency for nothing.
 */
/*! \brief Draws the composed game texture through the GLES2 Bicubic shader.
 *  The render target is switched back to the window before binding the
 *  SDL texture. No frame readback or CPU-side pixel copy is performed.
 */
bool EngineBase::PresentBicubicFrame(){
#ifdef __ANDROID__
	if(!bicubic_active || bicubic_failed || !bicubic_resources){
		return false;
	}
	SDL_SetRenderTarget(EDLRenderer,NULL);
	if(SDL_RenderFlush(EDLRenderer)!=0){
		bicubic_failed=true;
		bicubic_active=false;
		LogError("Bicubic: could not activate GLES renderer: %s",SDL_GetError());
		return false;
	}
	if(!CreateBicubicResources(bicubic_resources) ||
			!DrawBicubicTexture(bicubic_resources,
				EDLrendererTex->getSDLTexture(),width,height)){
		bicubic_failed=true;
		bicubic_active=false;
		LogError("Bicubic: GPU path unavailable; falling back to Linear");
		return false;
	}
	SDL_RenderPresent(EDLRenderer);
	return true;
#else
	bicubic_failed=true;
	bicubic_active=false;
	return false;
#endif
}

bool EngineBase::RefreshUpscaleFrame(){
#ifdef IKURADROID_AUTODRIVE
	static unsigned int xbrz_frames=0;
	static unsigned int xbrz_ms=0;
	unsigned int t0=SDL_GetTicks();
#endif

	// The letterbox factor: SDL_RenderGetViewport and, with a render
	// target bound, SDL_GetRendererOutputSize both report the target
	// (the native game frame), so the letterbox is computed from the
	// OS window size and the logical size the way
	// SDL_RenderSetLogicalSize does it (fit, keep aspect). Window
	// points equal renderer pixels on Android; a scaled desktop DPI
	// can only underestimate the factor, which stays the safe side.
	int outw=0,outh=0;
	if(window){
		SDL_GetWindowSize(window,&outw,&outh);
	}
	int f=0;
	if(outw>0 && outh>0 && width>0 && height>0){
		double fit=outw/(double)width;
		double fith=outh/(double)height;
		if(fith<fit){
			fit=fith;
		}
		f=(int)fit;
		if(f>6){
			f=6;
		}
	}

	// No room for an integer upscale: retire the pass for good
	if(f<2){
		upscale_active=false;
		LogError("Upscaler: xBRZ retired (output %dx%d vs game %dx%d)",
				outw,outh,width,height);
		return false;
	}

	// Reallocate the pass objects when the factor changed
	if(f!=upscale_factor){
		if(upscale_texture){
			SDL_DestroyTexture(upscale_texture);
			upscale_texture=0;
		}
		if(upscale_scaled){
			SDL_FreeSurface(upscale_scaled);
			upscale_scaled=0;
		}
		upscale_factor=f;
		LogError("Upscaler: xBRZ armed at %dx (%dx%d -> %dx%d)",
				f,width,height,width*f,height*f);
	}
	if(!upscale_texture){
		upscale_texture=SDL_CreateTexture(EDLRenderer,
				SDL_PIXELFORMAT_ARGB8888,SDL_TEXTUREACCESS_STREAMING,
				width*upscale_factor,height*upscale_factor);
		upscale_frame=SDL_CreateRGBSurfaceWithFormat(0,
				width,height,32,SDL_PIXELFORMAT_ARGB8888);
		upscale_scaled=SDL_CreateRGBSurfaceWithFormat(0,
				width*upscale_factor,height*upscale_factor,32,
				SDL_PIXELFORMAT_ARGB8888);
		if(!upscale_texture || !upscale_frame || !upscale_scaled){
			LogError("Upscaler: allocation failed: %s",SDL_GetError());
			upscale_active=false;
			return false;
		}
	}

	// Read the composed native frame back (the target is still active)
	if(SDL_RenderReadPixels(EDLRenderer,0,SDL_PIXELFORMAT_ARGB8888,
				upscale_frame->pixels,upscale_frame->pitch)!=0){
		LogError("Upscaler: readback failed: %s",SDL_GetError());
		return false;
	}

	// Some GLES backends store the readback bottom-up (see Paint())
	SDL_Surface *fl=EDL_ReadbackFlipped()?
		flip_surface(upscale_frame,FLIP_VERTICAL):upscale_frame;

	// The kernel itself
	EDL_ScaleXBRZ(fl,upscale_scaled,upscale_factor);

#ifdef IKURADROID_AUTODRIVE
	// Headless evidence: dump the exact pass input and output at the
	// first (empty startup) and the thirtieth (settled menu) frame
	if(getenv("IKURADROID_XBRZ_DUMP")){
		static int nframe=0;
		++nframe;
		if(nframe==1 || nframe==2 || nframe==3 || nframe==5 ||
				nframe==10 || nframe==30){
			char fb[64];
			snprintf(fb,sizeof(fb),"xbrz_in_%02d.bmp",nframe);
			SDL_SaveBMP(fl,fb);
			snprintf(fb,sizeof(fb),"xbrz_out_%02d.bmp",nframe);
			SDL_SaveBMP(upscale_scaled,fb);
			fprintf(stderr,"[xbrz] dumped in/out bitmaps, frame %d\n",nframe);
		}
	}
#endif

	if(fl!=upscale_frame){
		SDL_FreeSurface(fl);
	}

	// Upload and present: the logical-size fit only has to close the
	// small gap between factor*width and the real viewport from here
	SDL_SetRenderTarget(EDLRenderer,NULL);
	if(SDL_UpdateTexture(upscale_texture,0,upscale_scaled->pixels,
				upscale_scaled->pitch)!=0){
		LogError("Upscaler: upload failed: %s",SDL_GetError());
		return false;
	}
	SDL_RenderCopy(EDLRenderer,upscale_texture,0,0);
	SDL_RenderPresent(EDLRenderer);

#ifdef IKURADROID_AUTODRIVE
	// Headless evidence: the average pass cost, readback to upload
	xbrz_ms+=SDL_GetTicks()-t0;
	if(++xbrz_frames%100==0){
		fprintf(stderr,"[xbrz] %u frames, avg %u mS/frame\n",
				xbrz_frames,xbrz_ms/xbrz_frames);
		xbrz_frames=0;
		xbrz_ms=0;
	}
#endif
	return true;
}


/*! \brief Get visible widget at screen coordinate
 *  \param X Coordinate
 *  \param Y Coordinate
 *  \return Widget at coordinate or NULL if none
 */
Widget *EngineBase::GetWidgetAt(int X,int Y){
	// Find "top" of visible widgets
	Widget *wptr=0;
	Group *gptr=0;
	int gtop=0;
	gptr=widget_head->GetGroup(gtop);
	while(!wptr && gptr){
		wptr=gptr->GetWidget(X,Y);
		gptr=gptr->NextPtr;
	}
	return wptr;
}

/*! \brief Passes mouse click events into the engine
 *	\param Screen Screen surface
 *	\param X Screen X coordinate
 *	\param Y Screen Y coordinate
 */
void EngineBase::EventHostMouseLeftDown(SDL_Surface *Screen,int X,int Y){
	X=GetRelativeX(Screen,X);
	Y=GetRelativeY(Screen,Y);
	mx = X;
	my = Y;
		if(animations->GetWidgetCount()){
		// Cancel running animation
		SkipAnimation();
	}
	else{
		// Pass event to widgets
		Widget *wptr=GetWidgetAt(X,Y);
		// Touch taps carry no leading motion event, so track the
		// hover focus here exactly like EventHostMouseMove does:
		// pressed items light up their hover state before the
		// click is dispatched.
		if(wptr!=widget_focus){
			if(widget_head->CheckWidget(widget_focus)){
				widget_focus->FocusLeave();
			}
			widget_focus=wptr;
			if(widget_focus){
				widget_focus->FocusEnter();
			}
		}
		if(!wptr || !wptr->MouseLeftDown(X,Y)){
			EventBackgroundMouseLeftDown(X,Y);
		}
	}
}

/*! \brief Passes mouse click events into the engine
 *	\param Screen Screen surface
 *	\param X Screen X coordinate
 *	\param Y Screen Y coordinate
 */
void EngineBase::EventHostMouseLeftUp(SDL_Surface *Screen,int X,int Y){
	X=GetRelativeX(Screen,X);
	Y=GetRelativeY(Screen,Y);
	mx = X;
	my = Y;
	if(!animations->GetWidgetCount()){
		// Pass event to widgets
		Widget *wptr=GetWidgetAt(X,Y);
		// Mirror the motion-event focus tracking so releasing the
		// finger off every item drops the pressed item's highlight
		// (touch screens emit no trailing motion event on release).
		if(wptr!=widget_focus){
			if(widget_head->CheckWidget(widget_focus)){
				widget_focus->FocusLeave();
			}
			widget_focus=wptr;
			if(widget_focus){
				widget_focus->FocusEnter();
			}
		}
		if(!wptr || !wptr->MouseLeftUp(X,Y)){
			EventBackgroundMouseLeftUp(X,Y);
		}
	}
}

/*! \brief Drops a live touch without committing a click
 *      \param Screen Screen surface
 *      \param X Screen X coordinate
 *      \param Y Screen Y coordinate
 *
 *  The Java gesture layer forwards ACTION_DOWN the moment a finger
 *  lands so the hover states light up on touch, but a gesture that
 *  turns into a menu/cancel swipe, a second finger or a system
 *  cancel must never click. The synthetic zero-pressure UP lands
 *  here: only the tracked hover focus is dropped, the widgets see
 *  no press/release pair at all.
 */
void EngineBase::EventHostTouchCancel(SDL_Surface *Screen,int X,int Y){
	X=GetRelativeX(Screen,X);
	Y=GetRelativeY(Screen,Y);
	mx = X;
	my = Y;
	if(widget_head->CheckWidget(widget_focus)){
		widget_focus->FocusLeave();
	}
	widget_focus=0;
}

/*! \brief Passes mouse click events into the engine
 *	\param Screen Screen surface
 *	\param X Screen X coordinate
 *	\param Y Screen Y coordinate
 */
void EngineBase::EventHostMouseRightUp(SDL_Surface *Screen,int X,int Y){
	X=GetRelativeX(Screen,X);
	Y=GetRelativeY(Screen,Y);
	mx = X;
	my = Y;
	if(!animations->GetWidgetCount()){
		// Pass event to widgets
		Widget *wptr=GetWidgetAt(X,Y);
		if(!wptr || !wptr->MouseRightUp(X,Y)){
			EventBackgroundMouseRightUp(X,Y);
		}
	}
}

/*! \brief Passes mouse click events into the engine
 *	\param Screen Screen surface
 *	\param X Screen X coordinate
 *	\param Y Screen Y coordinate
 */
void EngineBase::EventHostMouseRightDown(SDL_Surface *Screen,int X,int Y){
	X=GetRelativeX(Screen,X);
	Y=GetRelativeY(Screen,Y);
	mx = X;
	my = Y;
	if(animations->GetWidgetCount()){
		// Cancel running animation
		SkipAnimation();
	}
	else{
		// Pass event to widgets
		Widget *wptr=GetWidgetAt(X,Y);
		if(!wptr || !wptr->MouseRightDown(X,Y)){
			EventBackgroundMouseRightDown(X,Y);
		}
	}
}

/*! \brief Passes mouse click events into the engine
 *	\param Screen Screen surface
 *	\param X Screen X coordinate
 *	\param Y Screen Y coordinate
 */
void EngineBase::EventHostMouseMove(SDL_Surface *Screen,int X,int Y){

	X=GetRelativeX(Screen,X);
	Y=GetRelativeY(Screen,Y);
	mx = X;
	my = Y;
	if(!animations->GetWidgetCount()){
#if ENGINE_HIDEMOUSE
		// Force cursor
		if(hidemouse<ENGINE_HIDEMOUSE){
			hidemouse++;
		}
		else if(hidemouse==ENGINE_HIDEMOUSE){
			SDL_ShowCursor(SDL_ENABLE);
			hidemouse++;
		}
#endif

		// Track focus
		Widget *wptr=GetWidgetAt(X,Y);
		if(wptr!=widget_focus){
			if(widget_head->CheckWidget(widget_focus)){
				widget_focus->FocusLeave();
			}
			widget_focus=wptr;
			if(widget_focus){
				widget_focus->FocusEnter();
			}
		}

		// Pass event to widgets
		if(!wptr || !wptr->MouseMove(X,Y)){
			EventBackgroundMouseMove(X,Y);
		}
	}
}

/*! \brief Decodes and distributes keyboard events
 *  \param Key SDL Keyboard symbol struct
 *
 *  Please note that most engine processing goes down in the KeyDown chain.
 */
void EngineBase::EventHostKeyUp(SDL_Keycode Key){
	if(animations->GetWidgetCount()){
	}
	else if(widget_head->CheckWidget(widget_focus)){
		// Pass to focused widget
		if(!widget_focus->KeyUp(Key)){
			EventBackgroundKeyUp(Key);
		}
	}
	else{
		// Register as noise
		EventBackgroundKeyUp(Key);
	}
}

/*! \brief Decodes and distributes keyboard events
 *  \param Key SDL Keyboard symbol struct
 *
 *  The engine only does minimal checking for system keys (Full screen, etc)
 *  and global hotkeys. Most of the keyboard processing goes down in the
 *  DialogBase class wich manages an onscreen group of widgets.
 */
void EngineBase::EventHostKeyDown(SDL_Keycode Key){
	// Check system combinations
	SDL_Keymod mod=SDL_GetModState();
	if((mod&KMOD_LALT || mod&KMOD_RALT)){
		if(Key==SDLK_F4){
			EventGameDialog(VD_SHUTDOWN);
		}
		else if(KEY_RETURN(Key)){
			SetFullscreen();
		}
		else if(Key==SDLK_0){
			renderer->SetScaler(GS_DEFAULT);
		}
		else if(Key==SDLK_1){
			renderer->SetScaler(GS_FAST);
		}
		else if(Key==SDLK_2){
			renderer->SetScaler(GS_NEAREST);
		}
		else if(Key==SDLK_3){
			renderer->SetScaler(GS_HQ2X);
		}
		else if(Key==SDLK_4){
			renderer->SetScaler(GS_HQ3X);
		}
		else if(Key==SDLK_5){
			renderer->SetScaler(GS_HQ4X);
		}

		// Repaint with new scaler
		for(int i=0;widget_head->GetGroup(i);i++){
			for(int j=0;GetWidget(i,j);j++){
				Widget *wptr=GetWidget(i,j);
				wptr->Refresh();
			}
		}

	}
	else if(Key==SDLK_F5){
		EventGameDialog(VD_LOAD);
	}
	else if(Key==SDLK_F6){
		EventGameDialog(VD_SAVE);
	}
	else if(Key==SDLK_F7){
		EventGameDialog(VD_OPTIONS);
	}
	else if(Key==SDLK_F8){
		EventGameDialog(VD_TITLE);
	}
	else if(Key==SDLK_F9){
		EventGameDialog(VD_SHUTDOWN);
	}
	else if(Key==SDLK_F10){
		// Dump screenshot
		SDL_Surface *tmp=EDL_CreateSurface(width,height);
		Paint(tmp);
		EDL_SaveSurface(tmp,"IkuraDroid");
		SDL_FreeSurface(tmp);
	}
	else if(Key==SDLK_F11){
		Cfg::System::Verbose=!Cfg::System::Verbose;
	}
	else if(animations->GetWidgetCount()){
		// Cancel running animation
		SkipAnimation();
	}
	else{
#if ENGINE_HIDEMOUSE
		// Disable cursor when using keyboard
		if(hidemouse>0){
			hidemouse--;
		}
		else if(hidemouse==0){
			SDL_ShowCursor(SDL_DISABLE);
			hidemouse--;
		}
#endif

		// Pass event to focused widget/dialog/engine
		if(widget_head->CheckWidget(widget_focus) &&
				widget_focus->GetVisible()){
			if(KEY_REFOCUS(Key)){
				// Find next non-obscured widget
				SetFocusNext();
			}
			else if(!widget_focus->KeyDown(Key)){
				// Unset focus and pass event to engine
				LogDebug("Engine drops keyboard focus");
				widget_focus->FocusLeave();
				widget_focus=0;
				EventBackgroundKeyDown(Key);
			}
		}
		else if(KEY_DIRECTION(Key)){
			// Find "top" visible widget capable of input
			SetFocusFirst();
		}
		else{
			// Pass event to engine
			LogDebug("Keyboard signal passed to engine");
			EventBackgroundKeyDown(Key);
		}
	}
}

/*! \brief Shifts keyboard focus from current to next widget
 *  \return True if a focus change occured
 */
bool EngineBase::SetFocusNext(){
	// Find next non-obscured widget
	bool retval=false;
	int sw=NativeWidth();
	int sh=NativeHeight();
	Widget *oldfocus=widget_focus;
	if(!widget_head->CheckWidget(widget_focus)){
		// Reset to first widget
		retval=SetFocusFirst();
	}
	else if(widget_focus->TestMouse(0,0) && widget_focus->TestMouse(sw,sh)){
		// Reset to first widget
		retval=SetFocusFirst();
	}
	else{
		// Find next widget
		widget_focus=0;
		bool oldsearch=true;
		Group *gptr=widget_head->GetGroup(0);
		while(!widget_focus && gptr){
			Widget *wptr=gptr->GetWidget(0);
			while(!widget_focus && wptr){
				if(wptr==oldfocus){
					oldsearch=false;
				}
				else if(oldsearch){
					// Wait for focused widget
				}
				else if(wptr->TestMouse(0,0) && wptr->TestMouse(sw,sh)){
					if(wptr->GetHittable() && wptr->GetVisible()){
						// Accept bottom widget but stop scan
						oldfocus->FocusLeave();
						wptr->FocusEnter();
						wptr->KeyDown(SDLK_TAB);
						widget_focus=wptr;
					}
				}
				else{
					// Search for hittable widgets
					if(wptr->GetHittable() && wptr->GetVisible()){
						//
						// Mayclub krever tabbing mellom overlappende
						// dialoger siden textview er fullskjerm. Vurder
						// om vi må sette en regel mot dette.
						//
						//if(!wptr->TestMouse(fx1,fy1)){
						//	if(!wptr->TestMouse(fx2,fy2)){
						//		int tx1=wptr->GetX();
						//		int ty1=wptr->GetY();
						//		int tx2=tx1+wptr->GetWidth();
						//		int ty2=ty1+wptr->GetHeight();
						//		if(!oldfocus->TestMouse(tx1,ty1)){
						//			if(!oldfocus->TestMouse(tx2,ty2)){
										oldfocus->FocusLeave();
										wptr->FocusEnter();
										wptr->KeyDown(SDLK_TAB);
										widget_focus=wptr;
						//			}
						//		}
						//	}
						//}
					}
				}
				wptr=wptr->NextPtr;
			}
			gptr=gptr->NextPtr;
		}
	}
	return retval;
}

/*! \brief Forces keyboard focus to top widget
 *  \return True if a focus change occured
 */
bool EngineBase::SetFocusFirst(){
	Widget *oldfocus=widget_focus;
	widget_focus=0;
	Group *gptr=widget_head->GetGroup(0);
	while(!widget_focus && gptr){
		Widget *wptr=gptr->GetWidget(0);
		while(!widget_focus && wptr){
			if(wptr->GetHittable() && wptr->GetVisible()){
				wptr->FocusEnter();
				wptr->KeyDown(SDLK_TAB);
				widget_focus=wptr;
			}
			wptr=wptr->NextPtr;
		}
		gptr=gptr->NextPtr;
	}
	return widget_focus && widget_focus!=oldfocus;
}

/*! \brief Forces keyboard focus to top widget
 *  \return True if a focus change occured
 */
bool EngineBase::SetFocusWidget(Widget *WidgetPtr){
	if(WidgetPtr->GetHittable() && WidgetPtr->GetVisible()){
		WidgetPtr->FocusEnter();
		WidgetPtr->KeyDown(SDLK_TAB);
		widget_focus=WidgetPtr;
		return true;
	}
	else{
		return false;
	}
}


/*! \brief Event that is called when no widgets has accepted an event
 *  \param X Screen coordinate
 *  \param Y Screen coordinate
 *  \return True if event was handled
 */
bool EngineBase::EventBackgroundMouseMove(int X,int Y){
	return false;
}

/*! \brief Event that is called when no widgets has accepted an event
 *  \param X Screen coordinate
 *  \param Y Screen coordinate
 *  \return True if event was handled
 */
bool EngineBase::EventBackgroundMouseLeftDown(int X,int Y){
	return false;
}

/*! \brief Event that is called when no widgets has accepted an event
 *  \param X Screen coordinate
 *  \param Y Screen coordinate
 *  \return True if event was handled
 */
bool EngineBase::EventBackgroundMouseRightDown(int X,int Y){
	return false;
}

/*! \brief Event that is called when no widgets has accepted an event
 *  \param X Screen coordinate
 *  \param Y Screen coordinate
 *  \return True if event was handled
 */
bool EngineBase::EventBackgroundMouseLeftUp(int X,int Y){
	return false;
}

/*! \brief Event that is called when no widgets has accepted an event
 *  \param X Screen coordinate
 *  \param Y Screen coordinate
 *  \return True if event was handled
 */
bool EngineBase::EventBackgroundMouseRightUp(int X,int Y){
	return false;
}

/*! \brief Event that is called when no widgets has accepted an event
 *  \param Key Pressed key
 *  \return True if event was handled
 */
bool EngineBase::EventBackgroundKeyDown(SDL_Keycode Key){
	return false;
}

/*! \brief Event that is called when no widgets has accepted an event
 *  \param Key Pressed key
 *  \return True if event was handled
 */
bool EngineBase::EventBackgroundKeyUp(SDL_Keycode Key){
	return false;
}

/*! \brief Event which signals the need for opening a specific dialog
 *  \param Dialog Dialog type to open
 */
void EngineBase::EventGameDialog(VN_DIALOGS Dialog){
}

/*! \brief Generates an SDL event which shuts down the host application
 *  \return True if event was handled
 */
bool EngineBase::EventGameShutdown(){
	int c=0;
	SDL_Event event;
	while(SDL_PollEvent(&event)){
		c++;
	}
	if(c){
		LogVerbose(EDL_Format("Flushed %d system events",c));
	}
	event.type=SDL_QUIT;
	SDL_PushEvent(&event);
	shutdown=true;
	return true;
}

/*! \brief Passes a tick event into client engine
 *  \return True if event was handled
 *
 *  Tickevents are supposed to monitor stuff without regards to framerate
 *  or other low priority tasks which should be kept in the process event.
 *
 *  EventGameProcess will only be called if this returned false
 */
bool EngineBase::EventGameTick(){
	return true;
}

/*! \brief Passes a process event into client engine
 *  \return True if event was handled
 *
 *  Returning false in this function will cause the engine to repeat the
 *  call until the designated time runs out.
 */
bool EngineBase::EventGameProcess(){
	return true;
}

/*! \brief Defines a short string that identifies the game
 *  \return Game identification code
 *
 *  The game code should not contain any whitespace or special letters
 *  as it will be used to generate gamespecific filenames such as
 *  savegames.
 */
const uString EngineBase::NativeID(){
	return "IkuraDroid";
}

/*! \brief Defines a name for the game
 *  \return Game name
 *
 *  Game name can contain whitespace and simular characters.
 */
const uString EngineBase::NativeName(){
	return PACKAGE_STRING;
}

/*! \brief Returns the games native with
 *  \return Native width in pixels
 */
const int EngineBase::NativeWidth(){
	return width;
}

/*! \brief Returns the games native height
 *  \return Native height in pixels
 */
const int EngineBase::NativeHeight(){
	return height;
}

