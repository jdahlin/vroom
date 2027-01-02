# os.environ.get('IN_COMMENT')
import os
environment = dict(os.environ, GIVEN_TO_CHILDREN='1')
path = os.environ['PATH']
added = os.environ.get('PY_ADDED', '')
also = os.getenv("PY_ALSO")
there = 'PY_TESTED' in os.environ
