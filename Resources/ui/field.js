(function () {
  'use strict';

  const vertexSource = `
    attribute vec2 position;
    varying vec2 uv;
    void main() {
      uv = vec2(position.x, -position.y) * 0.5 + 0.5;
      gl_Position = vec4(position, 0.0, 1.0);
    }
  `;

  const fragmentSource = `
    precision mediump float;
    varying vec2 uv;
    uniform sampler2D elevation;
    uniform vec2 slopeStep;

    vec3 sampleTerrain(vec2 point) {
      vec2 grid = vec2(4.0, 5.0);
      vec2 cell = clamp(point * grid - 0.5, vec2(0.0), grid - 1.0);
      vec2 origin = floor(cell);
      vec2 frac = fract(cell);
      frac = frac * frac * (3.0 - 2.0 * frac);
      return texture2D(elevation, (origin + frac + 0.5) / grid).rgb;
    }

    vec3 stoneColour(float height) {
      vec3 ink = vec3(0.055, 0.083, 0.112);
      vec3 slate = vec3(0.16, 0.25, 0.29);
      vec3 jade = vec3(0.33, 0.49, 0.45);
      vec3 quartz = vec3(0.66, 0.74, 0.67);
      vec3 colour = mix(ink, slate, smoothstep(0.0, 0.31, height));
      colour = mix(colour, jade, smoothstep(0.22, 0.67, height));
      return mix(colour, quartz, smoothstep(0.60, 1.0, height));
    }

    void main() {
      vec2 ripple = vec2(
        sin(uv.y * 18.0 + sin(uv.x * 12.0) * 1.3),
        sin(uv.x * 27.0 - cos(uv.y * 17.0) * 1.4));
      // Keep measured cell centres aligned with their interaction markers.
      vec2 offset = sin((uv * vec2(4.0, 5.0) - 0.5) * 3.14159) * ripple * vec2(0.024, 0.029);
      vec2 point = uv + offset;
      vec3 terrain = sampleTerrain(point);
      float h = terrain.r;
      float dx = sampleTerrain(point + vec2(slopeStep.x, 0.0)).r - sampleTerrain(point - vec2(slopeStep.x, 0.0)).r;
      float dy = sampleTerrain(point + vec2(0.0, slopeStep.y)).r - sampleTerrain(point - vec2(0.0, slopeStep.y)).r;
      float shade = clamp((dx + dy) * 2.5, -0.34, 0.30);
      float index = h * 12.0;
      float nearest = abs(fract(index + 0.5) - 0.5);
      float thickness = clamp(length(vec2(dx, dy)) * 1.25, 0.007, 0.22);
      float contour = (1.0 - smoothstep(thickness * 0.35, thickness * 1.2, nearest))
        * smoothstep(0.015, 0.11, h);
      float major = 1.0 - step(0.5, mod(floor(index + 0.5), 3.0));

      // Only established markers contribute colour. Opposite regions blend into neutral stone.
      float classification = terrain.b - terrain.g;
      float valley = pow(max(0.0, -classification), 1.2);
      float peak = pow(max(0.0, classification), 1.45);
      vec3 velvet = mix(vec3(0.135, 0.13, 0.29), vec3(0.39, 0.35, 0.55), smoothstep(0.01, 0.42, h));
      vec3 brass = mix(vec3(0.49, 0.27, 0.19), vec3(0.96, 0.79, 0.48), smoothstep(0.42, 0.94, h));
      vec3 colour = stoneColour(h);
      colour = mix(colour, velvet, valley * 0.94);
      colour = mix(colour, brass, peak * 0.98);
      colour *= 1.0 + shade;

      vec3 ink = mix(vec3(0.72, 0.83, 0.78), vec3(0.73, 0.69, 0.93), valley);
      ink = mix(ink, vec3(1.0, 0.89, 0.67), peak);
      colour = mix(colour, ink, contour * (0.23 + major * 0.30));
      float grain = fract(52.98 * fract(dot(mod(gl_FragCoord.xy, 67.0), vec2(0.06711, 0.00583))));
      colour += (grain - 0.5) * 0.020;
      gl_FragColor = vec4(colour, 1.0);
    }
  `;

  function compile(gl, type, source) {
    const shader = gl.createShader(type);
    gl.shaderSource(shader, source);
    gl.compileShader(shader);
    if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) {
      const message = gl.getShaderInfoLog(shader);
      gl.deleteShader(shader);
      throw new Error(message);
    }
    return shader;
  }

  function createWebGLTerrain(canvas) {
    const gl = canvas.getContext('webgl', { antialias: false, alpha: false, depth: false, stencil: false });
    if (!gl) return null;
    const program = gl.createProgram();
    const vertex = compile(gl, gl.VERTEX_SHADER, vertexSource);
    const fragment = compile(gl, gl.FRAGMENT_SHADER, fragmentSource);
    gl.attachShader(program, vertex);
    gl.attachShader(program, fragment);
    gl.deleteShader(vertex);
    gl.deleteShader(fragment);
    gl.linkProgram(program);
    if (!gl.getProgramParameter(program, gl.LINK_STATUS)) throw new Error(gl.getProgramInfoLog(program));
    gl.useProgram(program);

    const vertices = gl.createBuffer();
    gl.bindBuffer(gl.ARRAY_BUFFER, vertices);
    gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 1, -1, -1, 1, 1, 1]), gl.STATIC_DRAW);
    const position = gl.getAttribLocation(program, 'position');
    gl.enableVertexAttribArray(position);
    gl.vertexAttribPointer(position, 2, gl.FLOAT, false, 0, 0);

    const texture = gl.createTexture();
    gl.bindTexture(gl.TEXTURE_2D, texture);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
    const stepUniform = gl.getUniformLocation(program, 'slopeStep');
    gl.uniform1i(gl.getUniformLocation(program, 'elevation'), 0);
    const pixels = new Uint8Array(4 * 5 * 3);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGB, 4, 5, 0, gl.RGB, gl.UNSIGNED_BYTE, pixels);

    return (height, accents) => {
      const width = canvas.clientWidth;
      const heightPx = canvas.clientHeight;
      if (!width || !heightPx) return;
      const scale = Math.min(1.4, 1050 / width, 680 / heightPx);
      const w = Math.max(1, Math.round(width * scale));
      const h = Math.max(1, Math.round(heightPx * scale));
      if (canvas.width !== w || canvas.height !== h) {
        canvas.width = w;
        canvas.height = h;
      }
      for (let lane = 0; lane < 5; lane++) {
        for (let band = 0; band < 4; band++) {
          const offset = (lane * 4 + band) * 3;
          pixels[offset] = Math.round(255 * height[band][lane]);
          pixels[offset + 1] = Math.round(255 * accents.valley[band][lane]);
          pixels[offset + 2] = Math.round(255 * accents.peak[band][lane]);
        }
      }
      gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, 4, 5, gl.RGB, gl.UNSIGNED_BYTE, pixels);
      gl.viewport(0, 0, w, h);
      gl.uniform2f(stepUniform, 5 / w, 5 / h);
      gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
    };
  }

  window.createSoundField = function (canvas, fallback) {
    const tiles = Array.from({ length: 20 }, () => document.createElement('i'));
    fallback.replaceChildren(...tiles);
    let draw;
    try {
      draw = createWebGLTerrain(canvas);
    } catch (error) {
      console.warn('Sound terrain shader:', error);
    }
    canvas.hidden = !draw;
    canvas.addEventListener('webglcontextlost', () => { canvas.hidden = true; });

    return (heights, accents) => {
      if (!canvas.hidden) {
        draw(heights, accents);
        return;
      }
      tiles.forEach((tile, index) => {
        const band = index % 4;
        const lane = Math.floor(index / 4);
        const value = heights[band][lane];
        const neutral = [15 + value * 140, 23 + value * 151, 28 + value * 134];
        const classification = accents.peak[band][lane] - accents.valley[band][lane];
        const tint = classification >= 0 ? [224, 169, 106] : [64, 60, 109];
        const colour = neutral.map((channel, i) => Math.round(channel + (tint[i] - channel) * Math.abs(classification)));
        tile.style.backgroundColor = 'rgb(' + colour.join(', ') + ')';
      });
    };
  };
})();
