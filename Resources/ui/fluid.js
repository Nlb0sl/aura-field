/**
 * AURA FIELD — Multi-Vortex WebGL Fluid Shader Engine (MIT)
 * Supports up to 4 simultaneous Dark Gravity Vortices driven by
 * multi-pocket acoustic deficits, plus modern filmic aurora color grading.
 */
(function (global) {
  'use strict';

  const MAX_VORTICES = 4;

  class AuraFluidEngine {
    constructor(canvas) {
      this.canvas = canvas;
      this.vortices = [
        { x: 0.41, y: 0.52, strength: 0.62, primary: 1.0 }
      ];
      this.bands = [0.45, 0.22, 0.52, 0.30];
      this.rms = 0.32;
      this.pointer = { down: false, x: 0.5, y: 0.5, dx: 0, dy: 0 };
      this.time = 0;
      this.ok = false;

      this.initGL();
      this.bindPointer();
    }

    initGL() {
      const params = { alpha: false, depth: false, stencil: false, antialias: false, preserveDrawingBuffer: false };
      let gl = this.canvas.getContext('webgl2', params);
      this.isWebGL2 = Boolean(gl);
      if (!gl) {
        gl = this.canvas.getContext('webgl', params) || this.canvas.getContext('experimental-webgl', params);
      }
      if (!gl) {
        this.initFallback2D();
        return;
      }

      this.gl = gl;

      if (this.isWebGL2) {
        gl.getExtension('EXT_color_buffer_float');
        this.supportLinear = Boolean(gl.getExtension('OES_texture_float_linear'));
        this.halfFloatTexType = gl.HALF_FLOAT;
        this.rgbaFormat = { internalFormat: gl.RGBA16F, format: gl.RGBA };
        this.rgFormat = { internalFormat: gl.RG16F, format: gl.RG };
        this.rFormat = { internalFormat: gl.R16F, format: gl.RED };
      } else {
        const halfFloat = gl.getExtension('OES_texture_half_float');
        this.supportLinear = Boolean(gl.getExtension('OES_texture_half_float_linear'));
        this.halfFloatTexType = halfFloat ? halfFloat.HALF_FLOAT_OES : gl.UNSIGNED_BYTE;
        this.rgbaFormat = { internalFormat: gl.RGBA, format: gl.RGBA };
        this.rgFormat = { internalFormat: gl.RGBA, format: gl.RGBA };
        this.rFormat = { internalFormat: gl.RGBA, format: gl.RGBA };
      }

      if (!halfFloatAvailable(gl, this.isWebGL2, this.halfFloatTexType)) {
        this.halfFloatTexType = gl.UNSIGNED_BYTE;
        this.rgbaFormat = { internalFormat: gl.RGBA, format: gl.RGBA };
        this.rgFormat = { internalFormat: gl.RGBA, format: gl.RGBA };
        this.rFormat = { internalFormat: gl.RGBA, format: gl.RGBA };
      }

      this.buildPrograms();
      this.buildQuad();
      this.resize();
      this.ok = true;
    }

    initFallback2D() {
      this.ctx2d = this.canvas.getContext('2d');
      this.particles = Array.from({ length: 140 }, (_, i) => ({
        angle: (i / 140) * Math.PI * 2,
        radius: 0.12 + Math.random() * 0.42,
        speed: 0.004 + Math.random() * 0.01,
        hue: 185 + (i % 4) * 32
      }));
      this.resize();
    }

    buildQuad() {
      const gl = this.gl;
      this.quadBuf = gl.createBuffer();
      gl.bindBuffer(gl.ARRAY_BUFFER, this.quadBuf);
      gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, -1, 1, 1, 1, 1, -1]), gl.STATIC_DRAW);

      this.quadIdxBuf = gl.createBuffer();
      gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, this.quadIdxBuf);
      gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, new Uint16Array([0, 1, 2, 0, 2, 3]), gl.STATIC_DRAW);
    }

    compileShader(type, source) {
      const gl = this.gl;
      const shader = gl.createShader(type);
      gl.shaderSource(shader, source);
      gl.compileShader(shader);
      if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) {
        console.warn('Shader error:', gl.getShaderInfoLog(shader));
      }
      return shader;
    }

    createProgram(vertSrc, fragSrc) {
      const gl = this.gl;
      const prog = gl.createProgram();
      gl.attachShader(prog, this.compileShader(gl.VERTEX_SHADER, vertSrc));
      gl.attachShader(prog, this.compileShader(gl.FRAGMENT_SHADER, fragSrc));
      gl.linkProgram(prog);
      const uniforms = {};
      const count = gl.getProgramParameter(prog, gl.ACTIVE_UNIFORMS);
      for (let i = 0; i < count; i++) {
        const info = gl.getActiveUniform(prog, i);
        const name = info.name.replace(/\[0\]$/, '');
        uniforms[name] = gl.getUniformLocation(prog, info.name);
      }
      return { program: prog, uniforms };
    }

    buildPrograms() {
      const baseVert = `
        precision highp float;
        attribute vec2 aPosition;
        varying vec2 vUv;
        varying vec2 vL;
        varying vec2 vR;
        varying vec2 vT;
        varying vec2 vB;
        uniform vec2 texelSize;
        void main () {
          vUv = aPosition * 0.5 + 0.5;
          vL = vUv - vec2(texelSize.x, 0.0);
          vR = vUv + vec2(texelSize.x, 0.0);
          vT = vUv + vec2(0.0, texelSize.y);
          vB = vUv - vec2(0.0, texelSize.y);
          gl_Position = vec4(aPosition, 0.0, 1.0);
        }
      `;

      const splatFrag = `
        precision highp float;
        varying vec2 vUv;
        uniform sampler2D uTarget;
        uniform float aspectRatio;
        uniform vec3 color;
        uniform vec2 point;
        uniform float radius;
        void main () {
          vec2 p = vUv - point;
          p.x *= aspectRatio;
          vec3 splat = exp(-dot(p, p) / radius) * color;
          vec3 base = texture2D(uTarget, vUv).xyz;
          gl_FragColor = vec4(base + splat, 1.0);
        }
      `;

      const gravityFrag = `
        precision highp float;
        varying vec2 vUv;
        uniform sampler2D uTarget;
        uniform vec2 uVortexPos[${MAX_VORTICES}];
        uniform float uVortexStrength[${MAX_VORTICES}];
        uniform float uVortexPrimary[${MAX_VORTICES}];
        uniform int uVortexCount;
        uniform float aspectRatio;
        uniform float isDye;

        void main () {
          vec4 base = texture2D(uTarget, vUv);
          vec2 totalForce = vec2(0.0);
          float darkMul = 1.0;
          vec3 rimGlow = vec3(0.0);

          for (int i = 0; i < ${MAX_VORTICES}; i++) {
            if (i >= uVortexCount) break;
            float s = uVortexStrength[i];
            float primary = uVortexPrimary[i];
            vec2 p = vUv - uVortexPos[i];
            p.x *= aspectRatio;
            float d = length(p) + 0.001;

            if (isDye > 0.5) {
              float coreR = mix(0.085, 0.125, primary);
              float hole = 1.0 - smoothstep(0.0, coreR, d) * 0.90 * s;
              darkMul *= mix(1.0, hole, 0.22);
              float ringDist = (d - mix(0.048, 0.068, primary)) * 32.0;
              float rim = exp(-ringDist * ringDist) * 0.036 * s;
              vec3 c = mix(vec3(0.28, 0.52, 0.98), vec3(0.65, 0.28, 0.98), primary);
              rimGlow += c * rim;
            } else {
              vec2 inward = -normalize(p);
              vec2 swirl = vec2(-inward.y, inward.x);
              float falloff = exp(-d * 10.5) * s;
              totalForce += (inward * 0.58 + swirl * 1.25) * falloff * 0.24;
            }
          }

          if (isDye > 0.5) {
            gl_FragColor = vec4(base.rgb * darkMul + rimGlow, 1.0);
          } else {
            gl_FragColor = vec4(base.xy + totalForce, 0.0, 1.0);
          }
        }
      `;

      const advectionFrag = `
        precision highp float;
        varying vec2 vUv;
        uniform sampler2D uVelocity;
        uniform sampler2D uSource;
        uniform vec2 texelSize;
        uniform float dt;
        uniform float dissipation;
        void main () {
          vec2 coord = vUv - dt * texture2D(uVelocity, vUv).xy * texelSize;
          vec4 result = dissipation * texture2D(uSource, coord);
          gl_FragColor = result;
        }
      `;

      const divergenceFrag = `
        precision mediump float;
        varying vec2 vUv;
        varying vec2 vL;
        varying vec2 vR;
        varying vec2 vT;
        varying vec2 vB;
        uniform sampler2D uVelocity;
        void main () {
          float L = texture2D(uVelocity, vL).x;
          float R = texture2D(uVelocity, vR).x;
          float T = texture2D(uVelocity, vT).y;
          float B = texture2D(uVelocity, vB).y;
          float div = 0.5 * (R - L + T - B);
          gl_FragColor = vec4(div, 0.0, 0.0, 1.0);
        }
      `;

      const curlFrag = `
        precision mediump float;
        varying vec2 vUv;
        varying vec2 vL;
        varying vec2 vR;
        varying vec2 vT;
        varying vec2 vB;
        uniform sampler2D uVelocity;
        void main () {
          float L = texture2D(uVelocity, vL).y;
          float R = texture2D(uVelocity, vR).y;
          float T = texture2D(uVelocity, vT).x;
          float B = texture2D(uVelocity, vB).x;
          float vorticity = R - L - T + B;
          gl_FragColor = vec4(0.5 * vorticity, 0.0, 0.0, 1.0);
        }
      `;

      const vorticityFrag = `
        precision highp float;
        varying vec2 vUv;
        varying vec2 vL;
        varying vec2 vR;
        varying vec2 vT;
        varying vec2 vB;
        uniform sampler2D uVelocity;
        uniform sampler2D uCurl;
        uniform float curl;
        uniform float dt;
        void main () {
          float L = texture2D(uCurl, vL).x;
          float R = texture2D(uCurl, vR).x;
          float T = texture2D(uCurl, vT).x;
          float B = texture2D(uCurl, vB).x;
          float C = texture2D(uCurl, vUv).x;
          vec2 force = 0.5 * vec2(abs(T) - abs(B), abs(R) - abs(L));
          force /= length(force) + 0.0001;
          force *= curl * C;
          force.y *= -1.0;
          vec2 vel = texture2D(uVelocity, vUv).xy;
          gl_FragColor = vec4(vel + force * dt, 0.0, 1.0);
        }
      `;

      const pressureFrag = `
        precision mediump float;
        varying vec2 vUv;
        varying vec2 vL;
        varying vec2 vR;
        varying vec2 vT;
        varying vec2 vB;
        uniform sampler2D uPressure;
        uniform sampler2D uDivergence;
        void main () {
          float L = texture2D(uPressure, vL).x;
          float R = texture2D(uPressure, vR).x;
          float T = texture2D(uPressure, vT).x;
          float B = texture2D(uPressure, vB).x;
          float div = texture2D(uDivergence, vUv).x;
          float pressure = (L + R + B + T - div) * 0.25;
          gl_FragColor = vec4(pressure, 0.0, 0.0, 1.0);
        }
      `;

      const gradientFrag = `
        precision mediump float;
        varying vec2 vUv;
        varying vec2 vL;
        varying vec2 vR;
        varying vec2 vT;
        varying vec2 vB;
        uniform sampler2D uPressure;
        uniform sampler2D uVelocity;
        void main () {
          float L = texture2D(uPressure, vL).x;
          float R = texture2D(uPressure, vR).x;
          float T = texture2D(uPressure, vT).x;
          float B = texture2D(uPressure, vB).x;
          vec2 vel = texture2D(uVelocity, vUv).xy;
          vel.xy -= vec2(R - L, T - B);
          gl_FragColor = vec4(vel, 0.0, 1.0);
        }
      `;

      const displayFrag = `
        precision highp float;
        varying vec2 vUv;
        uniform sampler2D uTexture;
        void main () {
          vec3 c = texture2D(uTexture, vUv).rgb;
          // Deep obsidian gradient backdrop + crisp radial vignette
          vec2 centered = vUv - 0.5;
          float vig = 1.0 - dot(centered, centered) * 0.55;
          vec3 bg = vec3(0.016, 0.022, 0.044) * vig;
          vec3 glow = pow(max(c, 0.0), vec3(0.92)) * 1.38;
          vec3 outCol = bg + glow;
          outCol = outCol / (1.0 + outCol * 0.34);
          gl_FragColor = vec4(outCol, 1.0);
        }
      `;

      this.programs = {
        splat: this.createProgram(baseVert, splatFrag),
        gravity: this.createProgram(baseVert, gravityFrag),
        advection: this.createProgram(baseVert, advectionFrag),
        divergence: this.createProgram(baseVert, divergenceFrag),
        curl: this.createProgram(baseVert, curlFrag),
        vorticity: this.createProgram(baseVert, vorticityFrag),
        pressure: this.createProgram(baseVert, pressureFrag),
        gradient: this.createProgram(baseVert, gradientFrag),
        display: this.createProgram(baseVert, displayFrag)
      };
    }

    createFBO(w, h, formatSpec, filter) {
      const gl = this.gl;
      gl.activeTexture(gl.TEXTURE0);
      const texture = gl.createTexture();
      gl.bindTexture(gl.TEXTURE_2D, texture);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, filter);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, filter);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
      gl.texImage2D(gl.TEXTURE_2D, 0, formatSpec.internalFormat, w, h, 0, formatSpec.format, this.halfFloatTexType, null);

      const fbo = gl.createFramebuffer();
      gl.bindFramebuffer(gl.FRAMEBUFFER, fbo);
      gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, texture, 0);
      gl.viewport(0, 0, w, h);
      gl.clear(gl.COLOR_BUFFER_BIT);

      return {
        texture,
        fbo,
        width: w,
        height: h,
        texelSizeX: 1.0 / w,
        texelSizeY: 1.0 / h,
        attach: (id) => {
          gl.activeTexture(gl.TEXTURE0 + id);
          gl.bindTexture(gl.TEXTURE_2D, texture);
          return id;
        }
      };
    }

    createDoubleFBO(w, h, formatSpec, filter) {
      let fbo1 = this.createFBO(w, h, formatSpec, filter);
      let fbo2 = this.createFBO(w, h, formatSpec, filter);
      return {
        width: w,
        height: h,
        texelSizeX: fbo1.texelSizeX,
        texelSizeY: fbo1.texelSizeY,
        get read() { return fbo1; },
        get write() { return fbo2; },
        swap() { const tmp = fbo1; fbo1 = fbo2; fbo2 = tmp; }
      };
    }

    resize() {
      const dpr = Math.min(window.devicePixelRatio || 1, 2);
      const w = Math.max(2, Math.floor(this.canvas.clientWidth * dpr));
      const h = Math.max(2, Math.floor(this.canvas.clientHeight * dpr));
      this.canvas.width = w;
      this.canvas.height = h;

      if (!this.gl) return;
      const simW = Math.max(64, Math.floor(w * 0.25));
      const simH = Math.max(64, Math.floor(h * 0.25));
      const dyeW = Math.max(128, Math.floor(w * 0.5));
      const dyeH = Math.max(128, Math.floor(h * 0.5));
      const filter = this.supportLinear ? this.gl.LINEAR : this.gl.NEAREST;

      this.velocity = this.createDoubleFBO(simW, simH, this.rgFormat, filter);
      this.dye = this.createDoubleFBO(dyeW, dyeH, this.rgbaFormat, filter);
      this.divergence = this.createFBO(simW, simH, this.rFormat, this.gl.NEAREST);
      this.curl = this.createFBO(simW, simH, this.rFormat, this.gl.NEAREST);
      this.pressure = this.createDoubleFBO(simW, simH, this.rFormat, this.gl.NEAREST);
    }

    blit(target) {
      const gl = this.gl;
      if (target == null) {
        gl.viewport(0, 0, this.canvas.width, this.canvas.height);
        gl.bindFramebuffer(gl.FRAMEBUFFER, null);
      } else {
        gl.viewport(0, 0, target.width, target.height);
        gl.bindFramebuffer(gl.FRAMEBUFFER, target.fbo);
      }
      gl.bindBuffer(gl.ARRAY_BUFFER, this.quadBuf);
      gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, this.quadIdxBuf);
      gl.vertexAttribPointer(0, 2, gl.FLOAT, false, 0, 0);
      gl.enableVertexAttribArray(0);
      gl.drawElements(gl.TRIANGLES, 6, gl.UNSIGNED_SHORT, 0);
    }

    use(prog, target) {
      const gl = this.gl;
      gl.useProgram(prog.program);
      if (prog.uniforms.texelSize && target) {
        gl.uniform2f(prog.uniforms.texelSize, target.texelSizeX, target.texelSizeY);
      }
    }

    splat(x, y, dx, dy, color, radius = 0.0022) {
      if (!this.ok) return;
      const gl = this.gl;
      const aspect = this.canvas.width / Math.max(1, this.canvas.height);

      const pVel = this.programs.splat;
      this.use(pVel, this.velocity);
      gl.uniform1i(pVel.uniforms.uTarget, this.velocity.read.attach(0));
      gl.uniform1f(pVel.uniforms.aspectRatio, aspect);
      gl.uniform2f(pVel.uniforms.point, x, y);
      gl.uniform3f(pVel.uniforms.color, dx, dy, 0.0);
      gl.uniform1f(pVel.uniforms.radius, radius);
      this.blit(this.velocity.write);
      this.velocity.swap();

      const pDye = this.programs.splat;
      this.use(pDye, this.dye);
      gl.uniform1i(pDye.uniforms.uTarget, this.dye.read.attach(0));
      gl.uniform1f(pDye.uniforms.aspectRatio, aspect);
      gl.uniform2f(pDye.uniforms.point, x, y);
      gl.uniform3f(pDye.uniforms.color, color[0], color[1], color[2]);
      gl.uniform1f(pDye.uniforms.radius, radius * 1.3);
      this.blit(this.dye.write);
      this.dye.swap();
    }

    updateAudioState(frame) {
      if (Array.isArray(frame.bandEnergy) && frame.bandEnergy.length === 4) {
        this.bands = frame.bandEnergy;
      }
      this.rms = frame.rms ?? this.rms;

      const list = Array.isArray(frame.missingPockets) && frame.missingPockets.length
        ? frame.missingPockets
        : (frame.missingPocket ? [frame.missingPocket] : []);

      if (list.length) {
        this.vortices = list.slice(0, MAX_VORTICES).map((p) => ({
          x: p.x ?? 0.41,
          y: 1.0 - (p.y ?? 0.48),
          strength: Math.max(0.18, p.deficit ?? 0.5),
          primary: p.isPrimary ? 1.0 : 0.0
        }));
      }
    }

    uploadVortexUniforms(prog) {
      const gl = this.gl;
      const count = Math.min(MAX_VORTICES, this.vortices.length);
      const posArr = new Float32Array(MAX_VORTICES * 2);
      const strArr = new Float32Array(MAX_VORTICES);
      const priArr = new Float32Array(MAX_VORTICES);

      for (let i = 0; i < count; i++) {
        posArr[i * 2] = this.vortices[i].x;
        posArr[i * 2 + 1] = this.vortices[i].y;
        strArr[i] = this.vortices[i].strength;
        priArr[i] = this.vortices[i].primary;
      }

      gl.uniform1i(prog.uniforms.uVortexCount, count);
      gl.uniform2fv(prog.uniforms.uVortexPos, posArr);
      gl.uniform1fv(prog.uniforms.uVortexStrength, strArr);
      gl.uniform1fv(prog.uniforms.uVortexPrimary, priArr);
    }

    step(dt = 0.016) {
      this.time += dt;
      if (!this.ok) {
        this.stepFallback2D();
        return;
      }

      const gl = this.gl;
      const aspect = this.canvas.width / Math.max(1, this.canvas.height);

      // Modern aurora palette emitters across the 4 spectral bands
      const emitters = [
        { x: 0.21, y: 0.36, c: [0.08, 0.56, 0.98], e: this.bands[0] },
        { x: 0.41, y: 0.50, c: [0.36, 0.36, 0.98], e: this.bands[1] },
        { x: 0.62, y: 0.60, c: [0.06, 0.85, 0.78], e: this.bands[2] },
        { x: 0.80, y: 0.70, c: [0.78, 0.30, 0.98], e: this.bands[3] }
      ];

      emitters.forEach((em, idx) => {
        if (em.e > 0.08) {
          const ang = this.time * (0.9 + idx * 0.22) + idx * 1.57;
          const vx = Math.cos(ang) * (36 + em.e * 165);
          const vy = Math.sin(ang) * (36 + em.e * 165);
          const intensity = em.e * (0.11 + this.rms * 0.24);
          this.splat(
            em.x + Math.cos(ang * 0.65) * 0.025,
            em.y + Math.sin(ang * 0.65) * 0.025,
            vx, vy,
            [em.c[0] * intensity, em.c[1] * intensity, em.c[2] * intensity],
            0.0016 + em.e * 0.0020
          );
        }
      });

      if (this.pointer.down) {
        this.splat(this.pointer.x, this.pointer.y, this.pointer.dx * 12, this.pointer.dy * 12, [0.18, 0.78, 1.0], 0.0024);
        this.pointer.dx *= 0.5;
        this.pointer.dy *= 0.5;
      }

      // Multi-vortex gravity forces on velocity
      const pGrav = this.programs.gravity;
      this.use(pGrav, this.velocity);
      gl.uniform1i(pGrav.uniforms.uTarget, this.velocity.read.attach(0));
      gl.uniform1f(pGrav.uniforms.aspectRatio, aspect);
      gl.uniform1f(pGrav.uniforms.isDye, 0.0);
      this.uploadVortexUniforms(pGrav);
      this.blit(this.velocity.write);
      this.velocity.swap();

      // Curl + Vorticity
      this.use(this.programs.curl, this.velocity);
      gl.uniform1i(this.programs.curl.uniforms.uVelocity, this.velocity.read.attach(0));
      this.blit(this.curl);

      this.use(this.programs.vorticity, this.velocity);
      gl.uniform1i(this.programs.vorticity.uniforms.uVelocity, this.velocity.read.attach(0));
      gl.uniform1i(this.programs.vorticity.uniforms.uCurl, this.curl.attach(1));
      gl.uniform1f(this.programs.vorticity.uniforms.curl, 26.0);
      gl.uniform1f(this.programs.vorticity.uniforms.dt, dt);
      this.blit(this.velocity.write);
      this.velocity.swap();

      // Divergence + Pressure solve
      this.use(this.programs.divergence, this.velocity);
      gl.uniform1i(this.programs.divergence.uniforms.uVelocity, this.velocity.read.attach(0));
      this.blit(this.divergence);

      this.use(this.programs.pressure, this.pressure);
      gl.uniform1i(this.programs.pressure.uniforms.uDivergence, this.divergence.attach(0));
      for (let i = 0; i < 14; i++) {
        gl.uniform1i(this.programs.pressure.uniforms.uPressure, this.pressure.read.attach(1));
        this.blit(this.pressure.write);
        this.pressure.swap();
      }

      // Gradient subtract
      this.use(this.programs.gradient, this.velocity);
      gl.uniform1i(this.programs.gradient.uniforms.uPressure, this.pressure.read.attach(0));
      gl.uniform1i(this.programs.gradient.uniforms.uVelocity, this.velocity.read.attach(1));
      this.blit(this.velocity.write);
      this.velocity.swap();

      // Advect velocity & dye
      this.use(this.programs.advection, this.velocity);
      gl.uniform1i(this.programs.advection.uniforms.uVelocity, this.velocity.read.attach(0));
      gl.uniform1i(this.programs.advection.uniforms.uSource, this.velocity.read.attach(0));
      gl.uniform1f(this.programs.advection.uniforms.dt, dt);
      gl.uniform1f(this.programs.advection.uniforms.dissipation, 0.986);
      this.blit(this.velocity.write);
      this.velocity.swap();

      this.use(this.programs.advection, this.dye);
      gl.uniform2f(this.programs.advection.uniforms.texelSize, this.velocity.texelSizeX, this.velocity.texelSizeY);
      gl.uniform1i(this.programs.advection.uniforms.uVelocity, this.velocity.read.attach(0));
      gl.uniform1i(this.programs.advection.uniforms.uSource, this.dye.read.attach(1));
      gl.uniform1f(this.programs.advection.uniforms.dt, dt);
      gl.uniform1f(this.programs.advection.uniforms.dissipation, 0.970);
      this.blit(this.dye.write);
      this.dye.swap();

      // Carve multi-vortex dark gravity sinks in dye buffer
      this.use(pGrav, this.dye);
      gl.uniform1i(pGrav.uniforms.uTarget, this.dye.read.attach(0));
      gl.uniform1f(pGrav.uniforms.aspectRatio, aspect);
      gl.uniform1f(pGrav.uniforms.isDye, 1.0);
      this.uploadVortexUniforms(pGrav);
      this.blit(this.dye.write);
      this.dye.swap();

      // Display to screen
      this.use(this.programs.display, null);
      gl.uniform1i(this.programs.display.uniforms.uTexture, this.dye.read.attach(0));
      this.blit(null);
    }

    stepFallback2D() {
      const ctx = this.ctx2d;
      if (!ctx) return;
      const w = this.canvas.width;
      const h = this.canvas.height;
      ctx.fillStyle = 'rgba(4, 6, 12, 0.16)';
      ctx.fillRect(0, 0, w, h);
      const primary = this.vortices[0] || { x: 0.41, y: 0.52 };
      const vx = primary.x * w;
      const vy = (1.0 - primary.y) * h;

      for (const p of this.particles) {
        p.angle += p.speed * (1 + this.rms * 2.5);
        const px = vx + Math.cos(p.angle) * p.radius * Math.min(w, h) * 0.7;
        const py = vy + Math.sin(p.angle) * p.radius * Math.min(w, h) * 0.7;
        ctx.fillStyle = `hsla(${p.hue}, 85%, 64%, 0.75)`;
        ctx.beginPath();
        ctx.arc(px, py, 2.0 + this.rms * 2.2, 0, Math.PI * 2);
        ctx.fill();
      }
    }

    bindPointer() {
      const updatePos = (e) => {
        const rect = this.canvas.getBoundingClientRect();
        const nx = (e.clientX - rect.left) / Math.max(1, rect.width);
        const ny = 1.0 - (e.clientY - rect.top) / Math.max(1, rect.height);
        this.pointer.dx = (nx - this.pointer.x) * 40;
        this.pointer.dy = (ny - this.pointer.y) * 40;
        this.pointer.x = nx;
        this.pointer.y = ny;
      };
      this.canvas.addEventListener('pointerdown', (e) => { this.pointer.down = true; updatePos(e); });
      window.addEventListener('pointerup', () => { this.pointer.down = false; });
      this.canvas.addEventListener('pointermove', (e) => { if (this.pointer.down) updatePos(e); });
    }
  }

  function halfFloatAvailable(gl, isWebGL2, type) {
    const tex = gl.createTexture();
    gl.bindTexture(gl.TEXTURE_2D, tex);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
    const fmt = isWebGL2 ? gl.RGBA16F : gl.RGBA;
    gl.texImage2D(gl.TEXTURE_2D, 0, fmt, 4, 4, 0, gl.RGBA, type, null);
    const fbo = gl.createFramebuffer();
    gl.bindFramebuffer(gl.FRAMEBUFFER, fbo);
    gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, tex, 0);
    return gl.checkFramebufferStatus(gl.FRAMEBUFFER) === gl.FRAMEBUFFER_COMPLETE;
  }

  global.AuraFluidEngine = AuraFluidEngine;
})(window);
