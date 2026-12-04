/**
 * AURA FIELD — Gravitational Grid & Black-Hole Singularity Shader (MIT)
 * Renders an architectural white coordinate grid that gravitationally warps
 * around up to 4 acoustic deficit black holes, with audio-reactive spacetime ripples.
 */
(function (global) {
  'use strict';

  const MAX_HOLES = 4;

  class AuraFluidEngine {
    constructor(canvas) {
      this.canvas = canvas;
      this.holes = [
        { x: 0.41, y: 0.52, strength: 0.62, primary: 1.0 }
      ];
      this.bands = [0.45, 0.22, 0.52, 0.30];
      this.rms = 0.30;
      this.pointer = { down: false, x: 0.5, y: 0.5, energy: 0.0 };
      this.time = 0;
      this.ok = false;

      this.initGL();
      this.bindPointer();
    }

    initGL() {
      const params = { alpha: false, depth: false, stencil: false, antialias: true };
      const gl = this.canvas.getContext('webgl2', params)
        || this.canvas.getContext('webgl', params)
        || this.canvas.getContext('experimental-webgl', params);

      if (!gl) {
        this.initFallback2D();
        return;
      }

      this.gl = gl;
      this.buildProgram();
      this.buildQuad();
      this.resize();
      this.ok = true;
    }

    initFallback2D() {
      this.ctx2d = this.canvas.getContext('2d');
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

    buildProgram() {
      const gl = this.gl;
      const vertSrc = `
        precision highp float;
        attribute vec2 aPosition;
        varying vec2 vUv;
        void main () {
          vUv = aPosition * 0.5 + 0.5;
          gl_Position = vec4(aPosition, 0.0, 1.0);
        }
      `;

      const fragSrc = `
        precision highp float;
        varying vec2 vUv;

        uniform vec2 uResolution;
        uniform float uTime;
        uniform float uRms;
        uniform vec4 uBands;
        uniform vec2 uHolePos[${MAX_HOLES}];
        uniform float uHoleStrength[${MAX_HOLES}];
        uniform float uHolePrimary[${MAX_HOLES}];
        uniform int uHoleCount;
        uniform vec2 uPointer;
        uniform float uPointerEnergy;

        float analyticGrid(vec2 coord, float spacing, float lineWidth) {
          vec2 m = abs(mod(coord + spacing * 0.5, spacing) - spacing * 0.5);
          float d = min(m.x, m.y);
          return 1.0 - smoothstep(lineWidth * 0.5, lineWidth * 1.4, d);
        }

        void main () {
          float aspect = uResolution.x / max(1.0, uResolution.y);
          vec2 aspectVec = vec2(aspect, 1.0);
          vec2 uv = vUv;
          vec2 pAspect = uv * aspectVec;

          vec2 warpOffset = vec2(0.0);
          float holeMask = 0.0;
          float horizonRing = 0.0;
          float primaryRing = 0.0;
          float stressField = 0.0;

          // Gravitational lensing & spacetime contraction toward each black hole
          for (int i = 0; i < ${MAX_HOLES}; i++) {
            if (i >= uHoleCount) break;
            vec2 hPos = uHolePos[i] * aspectVec;
            float s = uHoleStrength[i];
            float pri = uHolePrimary[i];

            vec2 delta = pAspect - hPos;
            float dist = length(delta);
            vec2 dir = delta / max(dist, 0.0001);

            // Schwarzschild-like radius scaled by deficit & subtle audio breathing
            float rs = mix(0.024, 0.036, pri) * (0.65 + s * 0.60) + uRms * 0.004;

            // Gravitational pull bends nearby grid lines inward around the singularity
            float pull = (rs * rs * 5.2) / (dist * dist + rs * rs * 1.15);
            float ripple = sin(dist * 54.0 - uTime * 3.8 - float(i) * 1.3) * 0.0035 * (0.3 + uRms) * exp(-dist * 4.5);

            // Subtle frame-dragging twist near the event horizon
            vec2 tangent = vec2(-dir.y, dir.x);
            float drag = exp(-dist * 11.0) * 0.018 * (0.4 + s);

            warpOffset += -dir * (pull * 0.085 + ripple) + tangent * drag;

            // Accumulate local curvature stress for tonal shading
            stressField += exp(-dist * 8.5) * s;

            // Event horizon pure black singularity
            float edge = 0.0035;
            float inside = 1.0 - smoothstep(rs - edge, rs + edge, dist);
            holeMask = max(holeMask, inside);

            // Photon sphere / sharp accretion ring
            float ringDist = abs(dist - (rs + 0.0045));
            float ring = exp(-pow(ringDist / 0.0022, 2.0)) * (0.55 + 0.45 * s);
            horizonRing = max(horizonRing, ring);

            if (pri > 0.5) {
              float outerDist = abs(dist - (rs + 0.022 + sin(uTime * 2.5) * 0.002));
              primaryRing = max(primaryRing, exp(-pow(outerDist / 0.0014, 2.0)));
            }
          }

          // Interactive pointer gravitational ripple
          if (uPointerEnergy > 0.005) {
            vec2 pDelta = pAspect - uPointer * aspectVec;
            float pDist = length(pDelta);
            vec2 pDir = pDelta / max(pDist, 0.0001);
            float pWave = sin(pDist * 45.0 - uTime * 8.0) * exp(-pDist * 6.5) * 0.012 * uPointerEnergy;
            warpOffset += pDir * pWave;
          }

          // Apply acoustic micro-oscillation across the 4 horizontal frequency columns
          float colEnergy = 0.0;
          if (uv.x < 0.25) colEnergy = uBands.x;
          else if (uv.x < 0.50) colEnergy = uBands.y;
          else if (uv.x < 0.75) colEnergy = uBands.z;
          else colEnergy = uBands.w;

          vec2 warpedCoord = pAspect - warpOffset;
          warpedCoord.y += sin(warpedCoord.x * 16.0 + uTime * 2.2) * 0.0018 * colEnergy;

          // Fallback derivative support if fwidth isn't used in WebGL1 without extension:
          // Use clean analytic sine-grid with crisp anti-aliased thickness
          float minorGrid = analyticGrid(warpedCoord, 0.042, 0.0011);
          float majorGrid = analyticGrid(warpedCoord, 0.168, 0.0017);

          // Matte technical off-white paper canvas
          vec3 paper = vec3(0.955, 0.958, 0.965);
          // Slight cool metallic shadow near gravity wells
          paper -= vec3(0.055, 0.052, 0.048) * clamp(stressField, 0.0, 1.0);

          vec3 minorCol = vec3(0.82, 0.84, 0.875);
          vec3 majorCol = vec3(0.62, 0.65, 0.71);

          vec3 col = mix(paper, minorCol, minorGrid * 0.85);
          col = mix(col, majorCol, majorGrid * 0.90);

          // Crisp vertical zone divider lines at 25%, 50%, 75%
          float zoneDiv = 0.0;
          zoneDiv = max(zoneDiv, exp(-pow((uv.x - 0.25) * uResolution.x * 0.7, 2.0)));
          zoneDiv = max(zoneDiv, exp(-pow((uv.x - 0.50) * uResolution.x * 0.7, 2.0)));
          zoneDiv = max(zoneDiv, exp(-pow((uv.x - 0.75) * uResolution.x * 0.7, 2.0)));
          col = mix(col, vec3(0.76, 0.78, 0.82), zoneDiv * 0.7);

          // Signal vermilion-orange photon ring for targeted black hole, slate-black for secondary
          vec3 ringColor = mix(vec3(0.10, 0.11, 0.14), vec3(1.0, 0.23, 0.0), primaryRing);
          col = mix(col, ringColor, clamp(horizonRing, 0.0, 1.0));
          col = mix(col, vec3(1.0, 0.23, 0.0), clamp(primaryRing * 0.9, 0.0, 1.0));

          // Pure matte black singularity core
          col = mix(col, vec3(0.04, 0.045, 0.055), holeMask);

          gl_FragColor = vec4(col, 1.0);
        }
      `;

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

      this.prog = { program: prog, uniforms };
    }

    resize() {
      const dpr = Math.min(window.devicePixelRatio || 1, 2);
      const w = Math.max(2, Math.floor(this.canvas.clientWidth * dpr));
      const h = Math.max(2, Math.floor(this.canvas.clientHeight * dpr));
      this.canvas.width = w;
      this.canvas.height = h;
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
        this.holes = list.slice(0, MAX_HOLES).map((p) => ({
          x: p.x ?? 0.41,
          y: 1.0 - (p.y ?? 0.48),
          strength: Math.max(0.18, p.deficit ?? 0.5),
          primary: p.isPrimary ? 1.0 : 0.0
        }));
      }
    }

    step(dt = 0.016) {
      this.time += dt;
      this.pointer.energy *= 0.94;

      if (!this.ok) {
        this.stepFallback2D();
        return;
      }

      const gl = this.gl;
      const u = this.prog.uniforms;

      gl.viewport(0, 0, this.canvas.width, this.canvas.height);
      gl.useProgram(this.prog.program);

      gl.uniform2f(u.uResolution, this.canvas.width, this.canvas.height);
      gl.uniform1f(u.uTime, this.time);
      gl.uniform1f(u.uRms, this.rms);
      gl.uniform4f(u.uBands, this.bands[0], this.bands[1], this.bands[2], this.bands[3]);
      gl.uniform2f(u.uPointer, this.pointer.x, this.pointer.y);
      gl.uniform1f(u.uPointerEnergy, this.pointer.energy);

      const count = Math.min(MAX_HOLES, this.holes.length);
      const posArr = new Float32Array(MAX_HOLES * 2);
      const strArr = new Float32Array(MAX_HOLES);
      const priArr = new Float32Array(MAX_HOLES);

      for (let i = 0; i < count; i++) {
        posArr[i * 2] = this.holes[i].x;
        posArr[i * 2 + 1] = this.holes[i].y;
        strArr[i] = this.holes[i].strength;
        priArr[i] = this.holes[i].primary;
      }

      gl.uniform1i(u.uHoleCount, count);
      gl.uniform2fv(u.uHolePos, posArr);
      gl.uniform1fv(u.uHoleStrength, strArr);
      gl.uniform1fv(u.uHolePrimary, priArr);

      gl.bindBuffer(gl.ARRAY_BUFFER, this.quadBuf);
      gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, this.quadIdxBuf);
      gl.vertexAttribPointer(0, 2, gl.FLOAT, false, 0, 0);
      gl.enableVertexAttribArray(0);
      gl.drawElements(gl.TRIANGLES, 6, gl.UNSIGNED_SHORT, 0);
    }

    stepFallback2D() {
      const ctx = this.ctx2d;
      if (!ctx) return;
      const w = this.canvas.width;
      const h = this.canvas.height;
      ctx.fillStyle = '#F3F4F6';
      ctx.fillRect(0, 0, w, h);

      ctx.strokeStyle = '#D2D6DF';
      ctx.lineWidth = 1;
      const step = 36;
      for (let x = 0; x < w; x += step) {
        ctx.beginPath();
        for (let y = 0; y <= h; y += 16) {
          let dx = 0;
          for (const hole of this.holes) {
            const hx = hole.x * w;
            const hy = (1.0 - hole.y) * h;
            const dist = Math.hypot(x - hx, y - hy) + 24;
            dx += ((hx - x) / dist) * (hole.strength * 2800 / (dist * 1.1));
          }
          if (y === 0) ctx.moveTo(x + dx, y);
          else ctx.lineTo(x + dx, y);
        }
        ctx.stroke();
      }
      for (let y = 0; y < h; y += step) {
        ctx.beginPath();
        for (let x = 0; x <= w; x += 16) {
          let dy = 0;
          for (const hole of this.holes) {
            const hx = hole.x * w;
            const hy = (1.0 - hole.y) * h;
            const dist = Math.hypot(x - hx, y - hy) + 24;
            dy += ((hy - y) / dist) * (hole.strength * 2800 / (dist * 1.1));
          }
          if (x === 0) ctx.moveTo(x, y + dy);
          else ctx.lineTo(x, y + dy);
        }
        ctx.stroke();
      }
    }

    bindPointer() {
      const updatePos = (e) => {
        const rect = this.canvas.getBoundingClientRect();
        this.pointer.x = (e.clientX - rect.left) / Math.max(1, rect.width);
        this.pointer.y = 1.0 - (e.clientY - rect.top) / Math.max(1, rect.height);
        this.pointer.energy = 1.0;
      };
      this.canvas.addEventListener('pointerdown', (e) => { this.pointer.down = true; updatePos(e); });
      window.addEventListener('pointerup', () => { this.pointer.down = false; });
      this.canvas.addEventListener('pointermove', (e) => { if (this.pointer.down) updatePos(e); });
    }
  }

  global.AuraFluidEngine = AuraFluidEngine;
})(window);
