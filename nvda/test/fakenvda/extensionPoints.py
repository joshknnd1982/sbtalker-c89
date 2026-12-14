class Action:
    def __init__(self):
        self.handlers = []

    def register(self, f):
        self.handlers.append(f)

    def unregister(self, f):
        self.handlers.remove(f)

    def notify(self, **kw):
        for f in list(self.handlers):
            f(**kw)
