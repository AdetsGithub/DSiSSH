FROM dsissh-build
RUN apt-get update -qq && apt-get install -y -qq --no-install-recommends desmume xvfb xauth scrot xdotool && rm -rf /var/lib/apt/lists/*
