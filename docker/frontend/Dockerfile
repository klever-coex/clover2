ARG BUILDPLATFORM

FROM --platform=${BUILDPLATFORM} node:20-alpine AS builder
ARG CLOVER2_VERSION
ENV CLOVER2_VERSION=${CLOVER2_VERSION}

WORKDIR /app
COPY frontend .

RUN npm ci
RUN npm run lint
RUN npm run build

FROM nginx:1.29.3-alpine-slim

COPY --from=frontend-html /app/dist /usr/share/nginx/html

COPY docker/frontend/nginx.conf /etc/nginx/conf.d/default.conf

CMD ["nginx", "-g", "daemon off;"]
